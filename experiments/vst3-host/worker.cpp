// SPDX-License-Identifier: GPL-3.0-only
// Only this separately launched process loads a user-selected native module.
#include "project.hpp"
#include "plugin_motion.hpp"
#include "gesture_handler.hpp"
#include <functional>
#include <set>
#include "atomic_file.hpp"
#include "src/devices/digest.hpp"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/connectionproxy.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "state_buffer.h"
#include <array>
#include <bit>
#include <cmath>
#include <charconv>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <tuple>
#include "live_worker.hpp"

namespace fs=std::filesystem;
using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
void require(bool ok,const char* why) { if(!ok)throw std::runtime_error(why); }
std::string plain(const fs::path& path) {
    auto u=path.u8string(); return {u.begin(),u.end()};
}
std::string lower(std::string s) {
    for(char& c:s)if(c>='A'&&c<='Z')c=char(c-'A'+'a');
    return s;
}
fs::path binaryFor(const fs::path& bundle) {
    require(bundle.extension()==".vst3","Explicitly select a .vst3 bundle");
    if(fs::is_regular_file(bundle)){
#ifdef _WIN32
        return fs::canonical(bundle);
#else
        throw std::runtime_error("Expected a VST3 bundle directory");
#endif
    }
    const fs::path contents=bundle/"Contents";
    fs::path binary;
#if defined(_WIN32) && (defined(_M_ARM64) || defined(__aarch64__))
    binary=contents/"arm64-win"/(plain(bundle.stem())+".vst3");
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    binary=contents/"x86_64-win"/(plain(bundle.stem())+".vst3");
#elif defined(__aarch64__)
    binary=contents/"aarch64-linux"/(plain(bundle.stem())+".so");
#elif defined(__x86_64__)
    binary=contents/"x86_64-linux"/(plain(bundle.stem())+".so");
#else
    throw std::runtime_error("Host architecture unsupported");
#endif
    require(fs::is_regular_file(binary),"VST3 has no binary for this host");
    return fs::canonical(binary);
}
std::string digest(const fs::path& bundle) {
    std::ifstream in(binaryFor(bundle),std::ios::binary|std::ios::ate);
    const auto n=in.tellg();
    require(n>0 && n<=256*1024*1024,"Unsupported plugin binary size");
    std::vector<uint8_t> data(static_cast<size_t>(n)); in.seekg(0);
    require(bool(in.read(reinterpret_cast<char*>(data.data()),n)),"Could not read plugin binary");
    return ayaori::devices::sha256(data);
}
struct Component {
    IPtr<HostApplication> host=owned(new HostApplication);
    VST3::Hosting::Module::Ptr module;
    IPtr<IComponent> plugin;
    FUnknownPtr<IAudioProcessor> processor;
    bool initialized{},active{},processing{};
    std::string classId;
    Component(const Component&)=delete;
    Component()=default;
    void open(const fs::path& bundle,const std::string& id,bool effect=false) {
        std::string error; module=VST3::Hosting::Module::create(plain(bundle),error);
        if(!module)throw std::runtime_error("Plugin load: "+error);
        const auto& factory=module->getFactory(); factory.setHostContext(host.get());
        std::string selected=id;
        if(selected=="auto"){
            for(const auto& cls:factory.classInfos()){
                if(cls.category()!=kVstAudioEffectClass || cls.subCategoriesString().find(effect?"Fx":"Instrument")==std::string::npos)continue;
                require(selected=="auto","More than one matching VST3 class; choose an explicit class ID");
                selected=lower(cls.ID().toString());
            }
        }
        for(const auto& cls:factory.classInfos()){
            if(cls.category()!=kVstAudioEffectClass || lower(cls.ID().toString())!=selected) continue;
            classId=selected;
            plugin=factory.createInstance<IComponent>(cls.ID());
            require(bool(plugin),"Plugin factory rejected component");
            require(plugin->initialize(host.get())==kResultOk,"Plugin initialization failed");
            initialized=true;
            processor=FUnknownPtr<IAudioProcessor>(plugin.get());
            require(bool(processor),"No VST3 audio processor");
            return;
        }
        throw std::runtime_error("Selected plugin class not found");
    }
    ~Component() {
        if(processing)processor->setProcessing(false);
        if(active)plugin->setActive(false);
        if(initialized)plugin->terminate();
    }
    auto capture() {
        auto b=owned(new ayaori::probe::StateBuffer);
        require(plugin->getState(b.get())==kResultOk && b->good() && b->size() &&
                b->size()<=ayaori::VstBinding::MaxState,"Could not capture bounded processor state");
        return b->bytes();
    }
    void restore(const std::vector<uint8_t>& bytes) {
        auto b=owned(new ayaori::probe::StateBuffer(bytes));
        require(plugin->setState(b->rewindForRead())==kResultOk && b->good(),"Processor rejected saved state");
    }
    void start(int rate,int block,bool effect=false,const std::vector<uint8_t>* state=nullptr,int32 mode=kOffline) {
        require(plugin->getBusCount(kAudio,kInput)==int(effect) && plugin->getBusCount(kAudio,kOutput)==1 &&
                (effect || plugin->getBusCount(kEvent,kInput)>=1),"Expected one stereo bus per audio direction");
        SpeakerArrangement layout=SpeakerArr::kStereo;
        require(processor->setBusArrangements(effect?&layout:nullptr,int(effect),&layout,1)==kResultOk,"Stereo arrangement rejected");
        require(processor->canProcessSampleSize(kSample32)==kResultTrue,"No float32 audio");
        ProcessSetup setup{mode,kSample32,block,double(rate)};
        require(processor->setupProcessing(setup)==kResultOk,"Processing setup failed");
        require(plugin->activateBus(kAudio,kOutput,0,true)==kResultOk &&
                plugin->activateBus(effect?kAudio:kEvent,kInput,0,true)==kResultOk,"Bus activation failed");
        require(plugin->setActive(true)==kResultOk,"Activation failed"); active=true;
        // Some instruments initialize their internal event queue at activation.
        // Restore after activation, before the first processing block.
        if(state)restore(*state);
        const auto result=processor->setProcessing(true);
        require(result==kResultOk || result==kNotImplemented,"Could not start processing"); processing=true;
    }

    void stop() {
        if(processing){processor->setProcessing(false);processing=false;}
        if(active){plugin->setActive(false);active=false;}
    }
    using Control=ayaori::probe::ExposedControl;
    using Visit=std::function<void(IEditController&,const std::vector<Control>&)>;
    std::vector<Control> controls(const std::vector<uint8_t>& state,Visit visit={}){
        IPtr<IEditController> controller;
        FUnknownPtr<IEditController> combined(plugin.get());
        bool separate=false;
        if(combined)controller=combined.getInterface();
        else{
            TUID cid{};
            require(plugin->getControllerClassId(cid)==kResultOk,"No VST3 parameter controller");
            controller=module->getFactory().createInstance<IEditController>(VST3::UID(cid));
            require(bool(controller) && controller->initialize(host.get())==kResultOk,"VST3 controller initialization failed");
            separate=true;
        }
        struct Terminate { IEditController* c; bool active; ~Terminate(){if(active)c->terminate();} } end{controller.get(),separate};
        struct Connections {
            IPtr<ConnectionProxy> a,b;
            ~Connections(){if(b)b->disconnect();if(a)a->disconnect();}
        } links;
        if(separate){
            FUnknownPtr<IConnectionPoint> processorLink(plugin.get()),controllerLink(controller.get());
            if(processorLink && controllerLink){
                links.a=owned(new ConnectionProxy(processorLink.get()));
                links.b=owned(new ConnectionProxy(controllerLink.get()));
                require(links.a->connect(controllerLink.get())==kResultOk &&
                        links.b->connect(processorLink.get())==kResultOk,"Could not connect edit controller");
            }
        }
        auto buffer=owned(new ayaori::probe::StateBuffer(state));
        require(controller->setComponentState(buffer->rewindForRead())==kResultOk && buffer->good(),
                "Controller rejected stored state");
        const auto count=controller->getParameterCount();
        require(count>=0 && count<=8192,"Unsupported parameter count");
        std::vector<Control> result;
        std::set<ParamID> ids;
        auto plainField=[](const TChar* text){
            auto field=StringConvert::convert(text,128);
            for(char& c:field)if(static_cast<unsigned char>(c)<32 || c==127)c=' ';
            return field;
        };
        for(int i=0;i<count;++i){
            ParameterInfo info{};
            if(controller->getParameterInfo(i,info)!=kResultOk || info.id==kNoParamId
                || (info.flags&(ParameterInfo::kIsReadOnly|ParameterInfo::kIsHidden)))continue;
            const auto v=controller->getParamNormalized(info.id);
            if(!std::isfinite(v) || v<0 || v>1 || info.stepCount<0 || info.stepCount>65535)continue;
            auto label=plainField(info.title);
            if(label.empty())continue;
            require(ids.insert(info.id).second,"Ambiguous VST3 parameter id");
            String128 display{};
            const bool formatted=controller->getParamStringByValue(info.id,v,display)==kResultOk;
            const bool automatic=(info.flags&ParameterInfo::kCanAutomate) &&
                !(info.flags&ParameterInfo::kIsProgramChange) && label.size()<=192;
            result.push_back({info.id,std::move(label),v,info.stepCount,automatic,plainField(info.units),
                              formatted?plainField(display):std::string{}});
        }
        if(visit)visit(*controller,result);
        return result;
    }
    void change(ParamID id,double value,const std::vector<uint8_t>& state,bool effect) {
        start(48000,256,effect,&state);
        ParameterChanges changes(1);
        int32 index=0;
        auto* queue=changes.addParameterData(id,index);
        require(queue && queue->addPoint(0,value,index)==kResultOk,"Parameter queue rejected");
        float l[256]{},r[256]{},*channels[]={l,r};
        AudioBusBuffers bus{};bus.numChannels=2;bus.channelBuffers32=channels;
        ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;
        data.numSamples=256;data.numOutputs=1;data.outputs=&bus;data.inputParameterChanges=&changes;
        float dryL[256]{},dryR[256]{},*in[]={dryL,dryR};
        AudioBusBuffers input{};input.numChannels=2;input.channelBuffers32=in;
        if(effect){data.numInputs=1;data.inputs=&input;}
        require(processor->process(data)==kResultOk,"Parameter write failed");
        stop();
    }
};
// Prepare sparse changes in this worker, never on a Studio audio callback.
// Split on hard knots, including switches: many real processors sample only
// the last point per block. Ramps retain ordered block-relative offsets.
class RenderChanges {
    struct Point {int frame;ParamID id;double value;};
    std::vector<Point> events;
    std::vector<int> hard;
    size_t cursor=0,boundary=0;
    ParameterChanges changes;
public:
    explicit RenderChanges(Component& plugin,const ayaori::Song* song,int track,
            ayaori::DeviceKind kind,const ayaori::ClockMap& clock,const std::vector<uint8_t>* state){
        if(!song || !state)return;
        const auto active=[&](const ayaori::Automation& clip){
            const auto& k=clip.target.key;
            return !k.orphan && k.device==kind && k.bus()==track;
        };
        if(std::none_of(song->automation.begin(),song->automation.end(),active))return;
        const auto fields=plugin.controls(*state);
        int needed=0;
        for(const auto& clip:song->automation){
            if(!active(clip))continue;
            const auto key=clip.target.key;
            auto p=std::find_if(fields.begin(),fields.end(),[&](auto& v){return v.id==key.parameter;});
            require(p!=fields.end() && p->automate && p->name==clip.info.name &&
                    p->steps==clip.info.steps && clip.info.minimum==0 && clip.info.maximum==100 &&
                    clip.info.unit=="%","VST3 automation target no longer matches controller");
            ++needed;
        }
        changes.setMaxParameters(needed);
        ayaori::pluginControlPoints(*song,track,kind,clock,
            [&](const auto& key,const auto& info,int frame,double value,bool exact){
                require(events.size()<1024*1024,"Too many VST3 automation points");
                events.push_back({frame,key.parameter,info.normalized(value)});
                if(exact)hard.push_back(frame);
            });
        std::sort(hard.begin(),hard.end());
        std::sort(events.begin(),events.end(),[](auto a,auto b){
            return std::tie(a.frame,a.id)<std::tie(b.frame,b.id);
        });
    }
    int apply(ProcessData& data,int at,int count){
        data.inputParameterChanges=nullptr;
        if(cursor==events.size())return count;
        while(boundary<hard.size() && hard[boundary]<=at)++boundary;
        if(boundary<hard.size())count=std::min(count,hard[boundary]-at);
        changes.clearQueue();
        while(cursor<events.size() && events[cursor].frame<at+count){
            const auto& p=events[cursor++];
            int32 index=0;
            auto* queue=changes.addParameterData(p.id,index);
            require(p.frame>=at && queue && queue->addPoint(p.frame-at,p.value,index)==kResultOk,
                    "VST3 automation queue rejected a point");
        }
        if(changes.getParameterCount())data.inputParameterChanges=&changes;
        return count;
    }
};
struct NoteEvent { int at,id,key,velocity; bool on; };
void tag(std::ostream& out,const char* value){out.write(value,4);}
void le(std::ostream& out,uint32_t v,int n) {
    for(int i=0;i<n;++i)out.put(char((v>>(i*8))&255));
}
void render(Component& c,const ayaori::Song& song,int track,const fs::path& dest,const std::vector<uint8_t>& state) {
    constexpr int block=256, rate=48000;
    const auto plan=ayaori::compile(song,rate);
    std::vector<NoteEvent> score;
    int id=0;
    ayaori::forEachPlacedNote(song,track,[&](const ayaori::Note& n,int tick,int length){
        const int voice=++id;
        score.push_back({plan.clock.frame(tick),voice,n.pitch,n.velocity,true});
        score.push_back({plan.clock.frame(tick+length),voice,n.pitch,0,false});
    });
    std::sort(score.begin(),score.end(),[](auto a,auto b){return std::tie(a.at,a.on,a.id)<std::tie(b.at,b.on,b.id);});
    const int count=plan.frames; // Exact arrangement length; no implicit export extension.
    RenderChanges motion(c,&song,track,ayaori::DeviceKind::VstInstrument,plan.clock,&state);
    c.start(rate,block,false,&state);
    EventList events(64);
    std::array<float,block> left{},right{};
    float* buffers[]={left.data(),right.data()};
    AudioBusBuffers output{}; output.numChannels=2; output.channelBuffers32=buffers;
    ProcessContext context{}; context.sampleRate=rate;
    ProcessData input{}; input.processMode=kOffline; input.symbolicSampleSize=kSample32;
    input.numOutputs=1; input.outputs=&output; input.inputEvents=&events; input.processContext=&context;
    ayaori::io::writeAtomic(dest,[&](std::ostream& out){
        tag(out,"RIFF"); le(out,36u+4u*count,4); tag(out,"WAVE"); tag(out,"fmt "); le(out,16,4);
        le(out,1,2); le(out,2,2); le(out,rate,4); le(out,rate*4,4); le(out,4,2); le(out,16,2);
        tag(out,"data"); le(out,4u*count,4);
        std::size_t next=0;
        for(int at=0;at<count;) {
            input.numSamples=motion.apply(input,at,std::min(block,count-at)); output.silenceFlags=0;
            context.state=ProcessContext::kPlaying;
            context.projectTimeSamples=at;
            auto& current=events; current.clear(); left.fill(0); right.fill(0);
            for(;next<score.size() && score[next].at<at+input.numSamples;++next) {
                const auto n=score[next]; Steinberg::Vst::Event e{};
                e.busIndex=0; e.sampleOffset=n.at-at; e.flags=0;
                if(n.on) {
                    e.type=Steinberg::Vst::Event::kNoteOnEvent;
                    e.noteOn.noteId=n.id; e.noteOn.pitch=int16(n.key);
                    e.noteOn.velocity=float(n.velocity)/127.f;
                } else {
                    e.type=Steinberg::Vst::Event::kNoteOffEvent;
                    e.noteOff.noteId=n.id; e.noteOff.pitch=int16(n.key);
                }
                require(current.addEvent(e)==kResultOk,"Too many simultaneous VST3 events");
            }
            require(c.processor->process(input)==kResultOk,"Plugin render failed");
            for(int i=0;i<input.numSamples;++i)for(float* channel:buffers){
                require(std::isfinite(channel[i]),"Plugin returned non-finite audio");
                le(out,uint16_t(ayaori::quantize(channel[i])),2);
            }
            at+=input.numSamples;
        }
        // The last NoteOff may coincide with the end of the exclusive export
        // range. Stop/deactivate releases all voices without adding a frame.
        require(next==score.size() || std::all_of(score.begin()+next,score.end(),[&](auto n){return !n.on && n.at==count;}),
                "Not all notes reached the plugin");
    });
    std::cerr << "Rendered " << count << " stereo frames, " << score.size() << " MIDI events\n";
}
double normalized(const std::string& input) {
    double value=0;
    const auto [end,error]=std::from_chars(input.data(),input.data()+input.size(),value);
    require(error==std::errc{} && end==input.data()+input.size() && std::isfinite(value) &&
            value>=0 && value<=1,"Use a normalized value from 0 to 1");
    return value;
}
void effectRender(Component& c,const ayaori::Sample& dry,double mix,const fs::path& dest,
        const std::vector<uint8_t>* state=nullptr,const ayaori::Song* song=nullptr,int track=-1) {
    require(dry.channels==2 && dry.rate==48000,"Effect input must be 48 kHz stereo WAV");
    constexpr int block=256;
    const auto clock=song?ayaori::timeline(*song,dry.rate):ayaori::ClockMap{};
    RenderChanges motion(c,song,track,ayaori::DeviceKind::VstInsert,clock,state);
    c.start(dry.rate,block,true,state);
    require(c.processor->getLatencySamples()==0,"Effect needs delay compensation");
    float left[block]{},right[block]{},wetL[block]{},wetR[block]{};
    float* src[]={left,right},*wet[]={wetL,wetR};
    AudioBusBuffers input{},output{};input.numChannels=output.numChannels=2;
    input.channelBuffers32=src;output.channelBuffers32=wet;
    ProcessData data{};data.processMode=kOffline;data.symbolicSampleSize=kSample32;
    data.numOutputs=data.numInputs=1;data.outputs=&output;data.inputs=&input;
    const int count=dry.frames();
    ayaori::io::writeAtomic(dest,[&](std::ostream& out){
        tag(out,"RIFF"); le(out,36u+4u*count,4); tag(out,"WAVE"); tag(out,"fmt "); le(out,16,4);
        le(out,1,2); le(out,2,2); le(out,dry.rate,4); le(out,dry.rate*4,4); le(out,4,2); le(out,16,2);
        tag(out,"data"); le(out,4u*count,4);
        for(int at=0;at<count;){
            data.numSamples=motion.apply(data,at,std::min(block,count-at)); output.silenceFlags=0;
            for(int i=0;i<data.numSamples;++i)for(int ch=0;ch<2;++ch){
                src[ch][i]=dry.pcm[2*(at+i)+ch]/32768.f;wet[ch][i]=0.f;
            }
            if(mix>0)require(c.processor->process(data)==kResultOk,"External effect failed");
            for(int i=0;i<data.numSamples;++i)for(int ch=0;ch<2;++ch){
                require(std::isfinite(wet[ch][i]),"External effect returned non-finite audio");
                const auto pcm=mix==0?dry.pcm[2*(at+i)+ch]:ayaori::quantize(float(std::lerp(src[ch][i],wet[ch][i],mix)));
                le(out,uint16_t(pcm),2);
            }
            at+=data.numSamples;
        }
    });
    c.stop();
}

}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv) try {
#else
int main(int argc,char** argv) try {
#endif
    require(argc>=2,"Expected a VST3 worker command");
    const auto verb=plain(fs::path(argv[1]));
    if(verb=="fx" && argc==7){
        const auto dry=ayaori::readWav(fs::path(argv[2]));
        require(bool(dry),"Invalid effect source audio");
        const auto bundle=fs::canonical(fs::path(argv[3]));
        (void)binaryFor(bundle);
        const auto classId=lower(plain(fs::path(argv[4])));
        require(ayaori::VstBinding::hex(classId,32),"Invalid class ID");
        const auto output=fs::path(argv[6]);require(!fs::exists(output),"Output must be new");
        Component c;c.open(bundle,classId);
        effectRender(c,*dry,normalized(plain(fs::path(argv[5]))),output);
        return 0;
    }
    require(argc==9 || argc==7 || argc==6,"Invalid VST3 worker command");
    const auto index=plain(fs::path(argv[3]));
    int owner=0;
    const auto parsed=std::from_chars(index.data(),index.data()+index.size(),owner);
    require(parsed.ec==std::errc{} && parsed.ptr==index.data()+index.size() &&
            owner>=1 && owner<=ayaori::MaxTracks && index.front()!='0',
            "Invalid instrument track number");
    const int track=owner-1;
    const auto project=fs::canonical(fs::path(argv[2]));
    const auto bundle=fs::canonical(fs::path(argv[4]));
    auto song=ayaori::readSong(project);
    // Only binding a new instrument may claim an empty slot. An effect,
    // a stale render or a live request must never create a hidden channel.
    if (!song.tracks[track].active)
        require(verb=="bind" && argc==7 && song.activate(track),"Instrument track is inactive");
    const auto sha=digest(bundle);
    Component instance;
    if(verb=="live" && argc==6) {
        const auto& b=song.tracks[track].external.binding;
        require(plain(fs::path(argv[5]))=="--confirmed" && b && b->binarySha==sha,
                "Live monitoring needs an explicitly linked, matching instrument");
        auto replies=liveworker::reserve();
        instance.open(bundle,b->classId);
        liveworker::serve(instance,replies.get(),b->state);
    } else if(verb=="effect" && argc==7) {
        const auto& b=song.tracks[track].externalFx.source.binding;
        require(b && b->binarySha==sha,"Selected binary does not match the saved insert");
        const auto source=ayaori::readWav(fs::path(argv[5]));
        require(bool(source),"Invalid dry stem");
        const auto dest=fs::path(argv[6]);require(!fs::exists(dest),"Output must be new");
        instance.open(bundle,b->classId,true);
        effectRender(instance,*source,1,dest,&b->state,&song,track);
    } else if((verb=="relink" || verb=="relink-fx") && argc==6) {
        const bool effect=verb=="relink-fx";
        auto& t=song.tracks[track];
        auto& old=effect?t.externalFx.source.binding:t.external.binding;
        require(bool(old),"No saved VST3 binding to relink");
        const auto output=fs::path(argv[5]);require(!fs::exists(output),"Output must be new");
        instance.open(bundle,old->classId,effect);
        instance.start(48000,256,effect,&old->state);
        require(!effect || instance.processor->getLatencySamples()==0,"Effect needs delay compensation");
        instance.stop();
        if(old->binarySha!=sha)song.orphanOwner(track,effect?ayaori::DeviceKind::VstInsert:ayaori::DeviceKind::VstInstrument);
        auto linked=std::make_shared<ayaori::VstBinding>(*old);linked->binarySha=sha;
        old=std::move(linked);
        ayaori::saveSong(song,output);
    } else if((verb=="bind" || verb=="bind-fx") && argc==7) {
        auto id=lower(plain(fs::path(argv[5]))); require(id=="auto" || ayaori::VstBinding::hex(id,32),"Invalid class ID");
        const auto dest=fs::path(argv[6]); require(!fs::exists(dest),"Binding output must be a new project");
        const bool effect=verb=="bind-fx";
        instance.open(bundle,id,effect);
        if(effect){instance.start(48000,256,true);require(instance.processor->getLatencySamples()==0,"Effect needs delay compensation");instance.stop();}
        auto& target=song.tracks[track];
        auto& selected=effect?target.externalFx.source.binding:target.external.binding;
        if(effect)song.orphanOwner(track,ayaori::DeviceKind::VstInsert);else song.orphanSource(track);
        selected=std::make_shared<ayaori::VstBinding>(ayaori::VstBinding{instance.classId,sha,instance.capture()});
        ayaori::saveSong(song,dest);
    } else if((verb=="controls" || verb=="fields" || verb=="fields-fx" ||
               verb=="capture" || verb=="capture-fx") && argc==6) {
        const bool effect=verb.ends_with("-fx");
        const auto& row=song.tracks[track];
        const auto& b=effect?row.externalFx.source.binding:row.external.binding;
        require(b && b->binarySha==sha,"Selected binary does not match the saved track");
        const auto dest=fs::path(argv[5]);require(!fs::exists(dest),"Output must be new");
        instance.open(bundle,b->classId,effect);
        const bool listen=verb=="capture" || verb=="capture-fx";
        std::optional<ayaori::probe::GestureResult> result;
        auto controls=instance.controls(b->state,[&](auto& controller,const auto& fields){
            if(!listen)return;
#ifdef AYAORI_VST_CAPTURE_VIEW
            result=ayaori::probe::captureView(controller,fields);
#else
            throw std::runtime_error("Worker does not host native views");
#endif
        });
        ayaori::io::writeAtomic(dest,[&](std::ostream& out){
            out.imbue(std::locale::classic());out.precision(17);
            if(listen){
                if(result)out<<result->id<<'\t'<<result->value<<'\n';
                return;
            }
            for(const auto& item:controls){
                out<<item.id<<'\t'<<item.steps<<'\t'<<item.value<<'\t'<<item.name;
                if(verb!="controls")out<<'\t'<<int(item.automate)<<'\t'<<item.units<<'\t'<<item.display;
                out<<'\n';
            }
        });
    } else if((verb=="param" || verb=="param-fx") && argc==9) {
        const bool effect=verb=="param-fx";
        auto& row=song.tracks[track];
        auto& b=effect?row.externalFx.source.binding:row.external.binding;
        require(b && b->binarySha==sha,"Selected binary does not match the saved track");
        const auto id=plain(fs::path(argv[5]));
        ParamID pid=0;const auto [end,ec]=std::from_chars(id.data(),id.data()+id.size(),pid);
        require(ec==std::errc{} && end==id.data()+id.size() && pid!=kNoParamId,"Invalid parameter ID");
        const auto dest=fs::path(argv[8]);require(!fs::exists(dest),"Output must be a new project");
        require(plain(fs::path(argv[7]))=="--confirmed","Confirm an explicit parameter write");
        instance.open(bundle,b->classId,effect);
        const auto controls=instance.controls(b->state);
        require(std::any_of(controls.begin(),controls.end(),[&](const auto& c){return c.id==pid;}),
                "Parameter is missing or not editable");
        instance.change(pid,normalized(plain(fs::path(argv[6]))),b->state,effect);
        auto updated=std::make_shared<ayaori::VstBinding>(*b);updated->state=instance.capture();
        require(updated->state!=b->state,"Parameter did not change the stored state");
        b=std::move(updated);ayaori::saveSong(song,dest);
    } else if(verb=="render" && argc==6) {
        const auto& b=song.tracks[track].external.binding;
        require(b && b->binarySha==sha,"Selected binary does not match the saved track");
        const auto dest=fs::path(argv[5]); require(!fs::exists(dest),"Render output must be a new file");
        instance.open(bundle,b->classId);
        render(instance,song,track,dest,b->state);
    } else throw std::runtime_error("Unexpected command");
    return 0;
} catch(const std::exception& e) {
    std::cerr << "VST3 worker: " << e.what() << '\n';return 1;
}
