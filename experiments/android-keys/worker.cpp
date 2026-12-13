// SPDX-License-Identifier: GPL-3.0-only
// Isolated lab fixture: no embedded oscillators, scores, GUI or file player.
// The two headers are identical to desktop Live Keys at 26a02f5.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "../vst3-host/live_worker.hpp"
#include <filesystem>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
void check(bool ok,const char* message) { if(!ok)throw std::runtime_error(message); }

struct Instrument {
    IPtr<IComponent> component;
    FUnknownPtr<IAudioProcessor> processor;
    bool initialized=false, active=false, processing=false;
    explicit Instrument(IPtr<IComponent> value):component(value),processor(value.get()) {}
    void start(int rate,int block,bool effect,const std::vector<uint8_t>* state,int32 mode) {
        check(!effect && state && state->empty() && mode==kRealtime,"expected a fresh instrument");
        check(bool(processor) && component->getBusCount(kAudio,kInput)==0 &&
              component->getBusCount(kAudio,kOutput)==1 &&
              component->getBusCount(kEvent,kInput)>0,"Dexed buses unavailable");
        SpeakerArrangement stereo=SpeakerArr::kStereo;
        check(processor->setBusArrangements(nullptr,0,&stereo,1)==kResultOk &&
              processor->canProcessSampleSize(kSample32)==kResultTrue,"expected float stereo");
        ProcessSetup setup{mode,kSample32,block,double(rate)};
        check(processor->setupProcessing(setup)==kResultOk,"setupProcessing");
        check(component->activateBus(kAudio,kOutput,0,true)==kResultOk &&
              component->activateBus(kEvent,kInput,0,true)==kResultOk,"activateBus");
        check(component->setActive(true)==kResultOk,"setActive");
        active=true;
        auto status=processor->setProcessing(true);
        check(status==kResultOk || status==kNotImplemented,"setProcessing");
        processing=true;
    }
    void stop() {
        if(processing) { processor->setProcessing(false);processing=false; }
        if(active) { component->setActive(false);active=false; }
    }
    ~Instrument() { stop();if(initialized)component->terminate(); }
};
}

int main(int argc,char** argv) try {
    check(argc==2,"usage: keys Dexed.vst3");
    auto replies=liveworker::reserve();
#ifdef _WIN32
    check(SetStdHandle(STD_OUTPUT_HANDLE,reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stderr)))),
          "redirect plug-in diagnostics");
#endif
    auto context=owned(new HostApplication);
    auto path=std::filesystem::absolute(argv[1]).u8string();
    std::string error;
    auto module=VST3::Hosting::Module::create(std::string(path.begin(),path.end()),error);
    if(!module)throw std::runtime_error("cannot load VST3: "+error);
    auto& factory=module->getFactory();
    factory.setHostContext(context.get());
    check(factory.info().vendor()=="Digital Suburban","unexpected vendor");
    const VST3::UID id(0xABCDEF01,0x9182FAEB,0x44475342,0x44657864);
    for(const auto& cls:factory.classInfos()) {
        if(cls.category()!=kVstAudioEffectClass || cls.ID()!=id ||
           cls.name()!="Dexed" || cls.version()!="1.1.1")continue;
        auto plugin=factory.createInstance<IComponent>(cls.ID());
        check(bool(plugin),"createInstance");
        Instrument instrument(plugin);
        check(plugin->initialize(context.get())==kResultOk,"initialize");
        instrument.initialized=true;
        std::cerr<<"KEYS_PROCESSOR name=Dexed id="<<cls.ID().toString()<<" version="<<cls.version()<<'\n';
        liveworker::serve(instrument,replies.get(),{});
        std::cerr<<"KEYS_CLOSE_OK\n";
        return 0;
    }
    throw std::runtime_error("Dexed 1.1.1 processor missing");
} catch(const std::exception& e) {
    std::cerr<<"KEYS_ERROR "<<e.what()<<'\n';return 1;
}
