// SPDX-License-Identifier: GPL-3.0-only
// This executable contains no instrument. All samples come from IAudioProcessor.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "live_bus.h"
#include <filesystem>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace fs = std::filesystem;
using ayaori::probe::require;

// Some third-party instruments print an ASCII banner during initialization.
// Reserve a private stream before loading the module. Route library stdout
// to the diagnostic channel, including a separate Windows CRT if present.
static std::FILE* reserveReplies() {
#ifdef _WIN32
    int copy = _dup(_fileno(stdout));
    require(copy>=0,"duplicate reply pipe");
    auto* out = _fdopen(copy,"wb");
    if (!out) { _close(copy); throw std::runtime_error("open reply pipe"); }
    const bool ok = _dup2(_fileno(stderr),_fileno(stdout))==0 &&
        SetStdHandle(STD_OUTPUT_HANDLE,reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stderr))));
#else
    int copy = dup(fileno(stdout));
    require(copy>=0,"duplicate reply pipe");
    auto* out = fdopen(copy,"wb");
    if (!out) { close(copy); throw std::runtime_error("open reply pipe"); }
    const bool ok = dup2(fileno(stderr),fileno(stdout))>=0;
#endif
    if (!ok) { std::fclose(out); throw std::runtime_error("redirect plug-in output"); }
    return out;
}

int main(int argc,char** argv) try {
    ayaori::probe::binaryPipes();
    const bool control = argc==3 && std::string(argv[2])=="--expression-control";
    const bool dexed = argc==3 && std::string(argv[2])=="--dexed";
    require(argc==2 || control || dexed,"usage: stream plugin.vst3 [--expression-control|--dexed]");
    struct CloseFile { void operator()(std::FILE* f) const { std::fclose(f); } };
    std::unique_ptr<std::FILE,CloseFile> replies(dexed?reserveReplies():nullptr);
    auto context=owned(new HostApplication);
    std::string error;
    auto module=VST3::Hosting::Module::create(fs::absolute(argv[1]).u8string(),error);
    if (!module) throw std::runtime_error("VST3 module load: "+error);
    const auto& factory=module->getFactory();
    factory.setHostContext(context.get());
    std::cerr<<"VST3 factory: "<<factory.info().vendor()<<'\n';
    const VST3::UID referenceId(0x6EE65CD1,0xB83A4AF4,0x80AA7929,0xAEA6B8A0);
    const VST3::UID dexedId(0xABCDEF01,0x9182FAEB,0x44475342,0x44657864);
    const auto& processorId = dexed ? dexedId : referenceId;
    if (dexed) require(factory.info().vendor()=="Digital Suburban","unexpected Dexed vendor");
    for(const auto& cls:factory.classInfos()) {
        if(cls.category()!=kVstAudioEffectClass || cls.ID()!=processorId ||
           cls.name()!=(dexed?"Dexed":"Note Expression Synth")) continue;
        if (dexed) require(cls.version()=="1.1.1","unexpected Dexed version");
        std::cerr<<"processor: "<<cls.name()<<" class="<<cls.ID().toString()<<" version="<<cls.version()<<'\n';
        auto component=factory.createInstance<IComponent>(cls.ID());
        require(component!=nullptr,"factory.createInstance(IComponent)");
        require(component->initialize(context.get())==kResultOk,"component initialize");
        struct Terminate {
            IComponent* c;
            ~Terminate() { c->terminate(); }
        } lifecycle{component.get()};
        using ayaori::probe::Instrument;
        ayaori::probe::LiveBus bus(*component.get(),dexed?Instrument::Dexed:Instrument::NoteExpressionSynth);
        bus.configure();
        // Negative control: no editor exists to change the tuning bypass,
        // so both identical notes must sound like C4, never C4 then G4.
        ayaori::probe::Transport unchanged;
        bus.serve(control ? &unchanged : nullptr,dexed ? replies.get() : stdout);
        return 0;
    }
    throw std::runtime_error("requested VST3 processor not found");
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;
}
