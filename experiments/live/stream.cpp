// SPDX-License-Identifier: GPL-3.0-only
// This executable contains no instrument. All samples come from IAudioProcessor.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "live_bus.h"
#include <filesystem>

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace fs = std::filesystem;
using ayaori::probe::require;

int main(int argc,char** argv) try {
    ayaori::probe::binaryPipes();
    const bool control = argc==3 && std::string(argv[2])=="--expression-control";
    require(argc==2 || control,"usage: stream note-expression-synth.vst3 [--expression-control]");
    auto context=owned(new HostApplication);
    std::string error;
    auto module=VST3::Hosting::Module::create(fs::absolute(argv[1]).u8string(),error);
    if (!module) throw std::runtime_error("VST3 module load: "+error);
    const auto& factory=module->getFactory();
    factory.setHostContext(context.get());
    std::cerr<<"VST3 factory: "<<factory.info().vendor()<<'\n';
    const VST3::UID processorId(0x6EE65CD1,0xB83A4AF4,0x80AA7929,0xAEA6B8A0);
    for(const auto& cls:factory.classInfos()) {
        if(cls.category()!=kVstAudioEffectClass || cls.ID()!=processorId ||
           cls.name()!="Note Expression Synth") continue;
        std::cerr<<"processor: "<<cls.name()<<" class="<<cls.ID().toString()<<" version="<<cls.version()<<'\n';
        auto component=factory.createInstance<IComponent>(cls.ID());
        require(component!=nullptr,"factory.createInstance(IComponent)");
        require(component->initialize(context.get())==kResultOk,"component initialize");
        struct Terminate {
            IComponent* c;
            ~Terminate() { c->terminate(); }
        } lifecycle{component.get()};
        ayaori::probe::LiveBus bus(*component.get());
        bus.configure();
        // Negative control: no editor exists to change the tuning bypass,
        // so both identical notes must sound like C4, never C4 then G4.
        ayaori::probe::Transport unchanged;
        bus.serve(control ? &unchanged : nullptr);
        return 0;
    }
    throw std::runtime_error("reference Note Expression Synth processor not found");
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;
}
