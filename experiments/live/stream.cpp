// SPDX-License-Identifier: GPL-3.0-only
// This executable contains no instrument. All samples come from IAudioProcessor.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <cstdio>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif
#include <iostream>

#include <stdexcept>


using namespace Steinberg;
using namespace Steinberg::Vst;
namespace fs = std::filesystem;
constexpr int rate=48000, block=256;
constexpr ParamID noiseVolume=1; // NoteExpressionSynth::kParamNoiseVolume, SDK 3.8.1
constexpr int batch=4096;

static void check(bool ok, const std::string& stage) {
    if(!ok) throw std::runtime_error(stage);
}
// RAII teardown in reverse lifecycle order, before releasing the module.
struct Session {
    IPtr<IComponent> component;
    FUnknownPtr<IAudioProcessor> processor;
    bool initialized=false, active=false, processing=false;
    explicit Session(IPtr<IComponent> c):component(c),processor(c.get()){}
    ~Session() {
        if(processing) processor->setProcessing(false);
        if(active) component->setActive(false);
        if(initialized) component->terminate();
    }
    void setup(IHostApplication* host) {
        check(processor!=nullptr,"no IAudioProcessor");
        check(component->initialize(host)==kResultOk,"IComponent::initialize");
        initialized=true;
        check(component->getBusCount(kAudio,kInput)==0 &&
              component->getBusCount(kAudio,kOutput)==1 &&
              component->getBusCount(kEvent,kInput)>=1,"unexpected buses");
        SpeakerArrangement layout=SpeakerArr::kStereo;
        check(processor->setBusArrangements(nullptr,0,&layout,1)==kResultOk,"stereo arrangement");
        check(processor->canProcessSampleSize(kSample32)==kResultTrue,"float32 processing unsupported");
        ProcessSetup setup{kRealtime,kSample32,block,double(rate)};
        check(processor->setupProcessing(setup)==kResultOk,"setupProcessing");
        check(component->activateBus(kAudio,kOutput,0,true)==kResultOk &&
              component->activateBus(kEvent,kInput,0,true)==kResultOk,"activateBus");
        check(component->setActive(true)==kResultOk,"setActive");
        active=true;
        // The reference sample inherits AudioEffect's optional no-op implementation.
        auto result=processor->setProcessing(true);
        check(result==kResultOk || result==kNotImplemented,"setProcessing");
        processing=true;
        std::cerr<<"IAudioProcessor ready, realtime F32 stereo "<<rate<<" Hz, "<<block<<" frames\n";
    }
    // Pull protocol: one command requests exactly 4096 stereo frames.
    // The controller can change a note at any batch boundary, never stored
    // as a score or rendered ahead of the request. This is a worker, not
    // the device callback. No PCM file is read or written.
    void stream() {
        EventList events(4);
        ParameterChanges changes(1);
        int32 index=0;
        auto* noise=changes.addParameterData(noiseVolume,index);
        check(noise && noise->addPoint(0,0.,index)==kResultOk,"noise parameter");
        std::array<float,block> left{},right{};
        float* channels[]{left.data(),right.data()};
        AudioBusBuffers output{};
        output.numChannels=2;
        output.channelBuffers32=channels;
        ProcessData data{};
        data.processMode=kRealtime; data.symbolicSampleSize=kSample32;
        data.numOutputs=1; data.outputs=&output; data.inputEvents=&events;
        data.numSamples=block;
        std::array<int16_t,batch*2> pcm{};
        int calls=0,total=0,key=0,id=0;
        std::fputs("AYALIVE1",stdout);std::fflush(stdout);
        for(int seq=0;seq<256;++seq) {
            const int cmd=std::fgetc(stdin);
            if(cmd=='q') {
                check(key==0,"note left held");
                std::cerr<<"STREAM_END batches="<<seq<<" process="<<calls<<" events="<<total<<'\n';
                return;
            }
            check(cmd=='.' || cmd=='-' || cmd=='C' || cmd=='G',"unknown command / closed stream");
            for(int start=0;start<batch;start+=block) {
                left.fill(0);right.fill(0);events.clear();
                output.silenceFlags=0;
                data.inputParameterChanges=calls==0?&changes:nullptr;
                if(!start && cmd!='.') {
                    Event e{};e.busIndex=0;e.sampleOffset=0;
                    if(cmd=='-') {
                        check(key!=0,"unmatched release");
                        e.type=Event::kNoteOffEvent;e.noteOff.channel=0;
                        e.noteOff.noteId=id;e.noteOff.pitch=int16(key);
                        std::cerr<<"LIVE off "<<key<<" batch="<<seq<<'\n';
                        key=0;
                    } else {
                        check(key==0,"overlap");
                        key=cmd=='C'?60:67;
                        e.type=Event::kNoteOnEvent;e.noteOn.channel=0;
                        e.noteOn.noteId=++id;e.noteOn.pitch=int16(key);e.noteOn.velocity=.9f;
                        std::cerr<<"LIVE on "<<key<<" batch="<<seq<<'\n';
                    }
                    check(events.addEvent(e)==kResultOk,"add event");
                    ++total;
                }
                check(processor->process(data)==kResultOk,"process");
                ++calls;
                int at=start*2;
                for(int i=0;i<block;++i) for(float* channel:channels) {
                    const float sample=channel[i];
                    check(std::isfinite(sample) && std::abs(sample)<=1.f,"nonfinite or clipped output");
                    pcm[at++]=int16_t(std::lround(sample*32767.f));
                }
            }
            check(std::fputc(seq,stdout)==seq && std::fputc(cmd,stdout)==cmd &&
                  std::fwrite(pcm.data(),sizeof(int16_t),pcm.size(),stdout)==pcm.size() &&
                  std::fflush(stdout)==0,"PCM transport");
        }
        throw std::runtime_error("batch limit");
    }
};
int main(int argc,char** argv) try {
#ifdef _WIN32
    check(_setmode(_fileno(stdin),_O_BINARY)>=0 && _setmode(_fileno(stdout),_O_BINARY)>=0,
          "binary mode");
#endif
    check(argc==2,"usage: stream note-expression-synth.vst3");
    auto context=owned(new HostApplication);
    std::string error;
    auto module=VST3::Hosting::Module::create(fs::absolute(argv[1]).u8string(),error);
    check(bool(module),"VST3 module load: "+error);
    const auto& factory=module->getFactory();
    factory.setHostContext(context.get());
    std::cerr<<"VST3 factory: "<<factory.info().vendor()<<'\n';
    const VST3::UID processorId(0x6EE65CD1,0xB83A4AF4,0x80AA7929,0xAEA6B8A0);
    for(const auto& cls:factory.classInfos()) {
        if(cls.category()!=kVstAudioEffectClass || cls.ID()!=processorId ||
           cls.name()!="Note Expression Synth") continue;
        std::cerr<<"processor: "<<cls.name()<<" class="<<cls.ID().toString()<<" version="<<cls.version()<<'\n';
        auto component=factory.createInstance<IComponent>(cls.ID());
        check(component!=nullptr,"factory.createInstance(IComponent)");
        Session session(component);
        session.setup(context.get());
        session.stream();
        return 0;
    }
    throw std::runtime_error("reference Note Expression Synth processor not found");
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;
}
