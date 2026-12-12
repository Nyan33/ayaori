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
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace fs = std::filesystem;
constexpr int rate=48000, frames=168000, block=256;
constexpr ParamID noiseVolume=1; // NoteExpressionSynth::kParamNoiseVolume, SDK 3.8.1
using Pcm=std::vector<int16_t>;

static void check(bool ok, const std::string& stage) {
    if(!ok) throw std::runtime_error(stage);
}
struct Note { int start, end, pitch, velocity; };
static std::vector<Note> readNotes(const fs::path& path) {
    std::ifstream in(path);
    check(bool(in),"cannot read score");
    std::string line;
    std::vector<Note> notes;
    while(std::getline(in,line)) {
        if(line.empty() || line[0]=='#') continue;
        Note n{};
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);
        std::string extra;
        check((row>>n.start>>n.end>>n.pitch>>n.velocity) && !(row>>extra) &&
              n.start>=0 && n.end<frames && n.end>n.start && n.pitch>=0 && n.pitch<=127 &&
              n.velocity>=1 && n.velocity<=127 && (notes.empty() || n.start>=notes.back().end) &&
              notes.size()<128,"invalid monophonic test score");
        notes.push_back(n);
    }
    check(!notes.empty(),"empty test score");
    return notes;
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
        ProcessSetup setup{kOffline,kSample32,block,double(rate)};
        check(processor->setupProcessing(setup)==kResultOk,"setupProcessing");
        check(component->activateBus(kAudio,kOutput,0,true)==kResultOk &&
              component->activateBus(kEvent,kInput,0,true)==kResultOk,"activateBus");
        check(component->setActive(true)==kResultOk,"setActive");
        active=true;
        // The reference sample inherits AudioEffect's optional no-op implementation.
        auto result=processor->setProcessing(true);
        check(result==kResultOk || result==kNotImplemented,"setProcessing");
        processing=true;
        std::cout<<"IAudioProcessor ready, offline F32 stereo "<<rate<<" Hz, "<<block<<" frames\n";
    }
    Pcm render(const std::vector<Note>& score, bool silent) {
        Pcm pcm;pcm.reserve(frames*2);
        EventList events(256);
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
        data.processMode=kOffline;data.symbolicSampleSize=kSample32;
        data.numOutputs=1;data.outputs=&output;data.inputEvents=&events;
        int calls=0,total=0;
        for(int start=0; start<frames; start+=block) {
            left.fill(0);right.fill(0);events.clear();
            output.silenceFlags=0;
            data.numSamples=std::min(block,frames-start);
            data.inputParameterChanges=start==0?&changes:nullptr;
            if(!silent) for(size_t id=0; id<score.size(); ++id) {
                const auto& n=score[id];
                for(int pos : {n.start,n.end}) {
                    if(pos<start || pos>=start+data.numSamples) continue;
                    Event e{};e.busIndex=0;e.sampleOffset=pos-start;
                    if(pos==n.start) {
                        e.type=Event::kNoteOnEvent;e.noteOn.channel=0;
                        e.noteOn.noteId=int32(id+1);e.noteOn.pitch=int16(n.pitch);
                        e.noteOn.velocity=n.velocity/127.f;
                    } else {
                        e.type=Event::kNoteOffEvent;e.noteOff.channel=0;
                        e.noteOff.noteId=int32(id+1);e.noteOff.pitch=int16(n.pitch);
                    }
                    check(events.addEvent(e)==kResultOk,"IEventList::addEvent");
                    ++total;
                    std::cout<<(pos==n.start?"on ":"off ")<<n.pitch<<" frame="<<pos
                             <<" offset="<<e.sampleOffset<<'\n';
                }
            }
            check(processor->process(data)==kResultOk,"IAudioProcessor::process");
            ++calls;
            for(int i=0;i<data.numSamples;++i) for(float* channel : channels) {
                const float sample=channel[i];
                check(std::isfinite(sample) && std::abs(sample)<=1.f,"nonfinite or clipped output");
                pcm.push_back(static_cast<int16_t>(std::lround(sample*32767.f)));
            }
        }
        check(total==(silent?0:int(score.size()*2)),"missing events");
        std::cout<<"process calls="<<calls<<" events="<<total<<" samples/channel="<<pcm.size()/2<<'\n';
        return pcm;
    }
};
static void writeWave(const fs::path& path,const Pcm& pcm) {
    check(!fs::exists(path),"output exists; choose a fresh WAV path");
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    auto put=[&](uint32_t x,int n){while(n--){out.put(char(x&255));x>>=8;}};
    out<<"RIFF";put(36+4*frames,4);out<<"WAVEfmt ";put(16,4);put(1,2);put(2,2);
    put(rate,4);put(rate*4,4);put(4,2);put(16,2);out<<"data";put(4*frames,4);
    for(auto x:pcm) put(uint16_t(x),2);
    out.close();
}
int main(int argc,char** argv) try {
    std::cout<<std::unitbuf;
    check(argc==4 || (argc==5 && std::string(argv[4])=="--silent"),
          "usage: host note-expression-synth.vst3 notes.csv new.wav [--silent]");
    auto score=readNotes(argv[2]);
    auto context=owned(new HostApplication);
    std::string error;
    auto module=VST3::Hosting::Module::create(fs::absolute(argv[1]).u8string(),error);
    check(bool(module),"VST3 module load: "+error);
    const auto& factory=module->getFactory();
    factory.setHostContext(context.get());
    std::cout<<"VST3 factory: "<<factory.info().vendor()<<'\n';
    const VST3::UID processorId(0x6EE65CD1,0xB83A4AF4,0x80AA7929,0xAEA6B8A0);
    for(const auto& cls:factory.classInfos()) {
        if(cls.category()!=kVstAudioEffectClass || cls.ID()!=processorId ||
           cls.name()!="Note Expression Synth") continue;
        std::cout<<"processor: "<<cls.name()<<" class="<<cls.ID().toString()<<" version="<<cls.version()<<'\n';
        auto component=factory.createInstance<IComponent>(cls.ID());
        check(component!=nullptr,"factory.createInstance(IComponent)");
        Session session(component);
        session.setup(context.get());
        auto pcm=session.render(score,argc==5);
        bool hasSignal=std::any_of(pcm.begin(),pcm.end(),[](int16_t v){return v!=0;});
        check(hasSignal==(argc==4),"signal/silence mismatch");
        writeWave(argv[3],pcm);
        return 0;
    }
    throw std::runtime_error("reference Note Expression Synth processor not found");
} catch(const std::exception& e) {
    std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;
}
