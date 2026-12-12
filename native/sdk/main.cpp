// SPDX-License-Identifier: GPL-3.0-only
#include "media.hpp"
#include "preset.hpp"
#include "sequence.hpp"
#include "../host/wav.hpp"
#include <charconv>
#include <cstdlib>
#include <iostream>

namespace {
using namespace ayaori::sdk;
using ay::check;
constexpr uint32_t rate=48000,step=6000,duration=32*step+rate/4;
constexpr auto usage=R"(ayplug list <absolute-directory>
ayplug probe <absolute-package> <trusted-sha256>
ayplug import <absolute-project> <absolute-bank-file>
ayplug render <absolute-instrument> <pin> <absolute-effect> <pin> <new.wav>
  [--project <absolute-project>] [--bank source|insert <key>]
  [--load <patch>] [--save <new-patch>]
  [--set source|insert <parameter-id> <value>]
  [--at <sample> source|insert <parameter-id> <value>]
Use trusted, immutable local builds only. list reads metadata, not code.
)";
struct Event {bool insert;uint32_t id;float value;};
struct Options {
    fs::path project,load,save;
    std::string source_key,insert_key;
    std::vector<Event> values;
    Events source,insert;
};
uint32_t integer(std::string_view s) {
    uint32_t value{};auto end=s.data()+s.size();auto r=std::from_chars(s.data(),end,value);
    check(r.ec==std::errc{} && r.ptr==end,"expected an unsigned integer");return value;
}
float decimal(const char* s) {
    char* end=nullptr;float value=std::strtof(s,&end);
    check(end!=s && !*end && std::isfinite(value),"invalid value");return value;
}
Options options(int argc,char** argv) {
    Options out;
    int i=7;
    auto next=[&](){check(i<argc,"incomplete option");return argv[i++];};
    auto insert=[&](){
        std::string_view label=next();
        check(label=="insert" || label=="source","expected source or insert");return label=="insert";
    };
    while(i<argc) {
        std::string_view flag=next();
        if(flag=="--load")out.load=next();
        else if(flag=="--save")out.save=next();
        else if(flag=="--project")out.project=next();
        else if(flag=="--bank"){auto& key=insert()?out.insert_key:out.source_key;key=next();}
        else if(flag=="--set" || flag=="--at"){
            const auto time=flag=="--at"?integer(next()):0;
            check(time<duration,"event is outside the cue");
            const auto fx=insert();const auto id=integer(next());const auto value=decimal(next());
            if(flag=="--set")out.values.push_back({fx,id,value});
            else (fx?out.insert:out.source).push_back(automate(time,id,value));
        } else throw std::invalid_argument("unknown option");
    }
    check(out.load.empty() || (out.source_key.empty() && out.insert_key.empty()),
          "a saved patch already declares its bank keys");
    return out;
}
void fresh(const fs::path& path) {
    check(!path.empty() && !fs::exists(path) && !fs::is_symlink(path) &&
          fs::is_directory(fs::absolute(path).parent_path()),"choose new output files in an existing folder");
}
// Two bars at 120 BPM. Only note messages, so a custom sampler can play too.
Events phrase() {
    constexpr uint8_t tune[]{62,69,72,76,74,69,65,67,62,69,72,74,77,76,72,69};
    Notes notes;
    for(uint32_t i=0;i<16;++i){
        const auto start=i*2*step;
        if(i%4==0)notes.midi(start,0x91,i==8?43:50,78);
        notes.midi(start,0x90,tune[i],i%4?99:120);
        notes.midi(start+step+2500,0x80,tune[i],0);
        if(i%4==3)notes.midi(start+step+3000,0x81,i==11?43:50,0);
    }
    notes.events.push_back(panic(duration-1));
    return std::move(notes.events);
}
void write_patch(const fs::path& path,std::span<const uint8_t> bytes) {
    fresh(path);std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    out.close();check(bool(out),"preset write failed");
}
void render(int argc,char** argv) {
    auto opt=options(argc,argv);
    fs::path dest=argv[6];fresh(dest);
    if(!opt.save.empty()){
        fresh(opt.save);
        check(fs::weakly_canonical(opt.save)!=fs::weakly_canonical(dest),"use distinct preset and WAV files");
    }
    Module source({argv[2],argv[3]}),insert({argv[4],argv[5]});
    Instance synth(source,rate),fx(insert,rate);
    check(source.api().role==AY_INSTRUMENT_V2 && insert.api().role==AY_EFFECT_V2,"expected instrument then effect");
    auto st=Pair{{source.metadata().id,opt.source_key,{}},{insert.metadata().id,opt.insert_key,{}}};
    if(!opt.load.empty())st=decode(ay::readBounded(opt.load,AY_MAX_STATE*2+512));
    check(st.source.id==source.metadata().id && st.insert.id==insert.metadata().id,"patch is for other modules");
    if(!st.source.bank.empty()||!st.insert.bank.empty()) {
        check(!opt.project.empty(),"choose the project containing this patch's media");
        MediaStore media(opt.project);
        if(!st.source.bank.empty())check(synth.bind(media.open(st.source.bank).get()),"instrument rejected bank");
        if(!st.insert.bank.empty())check(fx.bind(media.open(st.insert.bank).get()),"effect rejected bank");
    }
    if(!opt.load.empty())check(synth.load(st.source.state) && fx.load(st.insert.state),"patch rejected");
    for(auto edit:opt.values)check((edit.insert?fx:synth).set(edit.id,edit.value),"invalid setting");
    if(!opt.save.empty()){st.source.state=synth.save();st.insert.state=fx.save();}
    auto notes=(source.api().flags&AY_MIDI_V2)?phrase():Events{};
    notes.insert(notes.end(),opt.source.begin(),opt.source.end());
    Chain chain(synth,fx,std::move(notes),std::move(opt.insert));
    std::vector<float> audio(2*duration);
    for(uint32_t start=0;start<duration;start+=128)
        check(chain.render(audio.data()+2*start,std::min(128u,duration-start))==AY_OK,"process failed");
    float peak=0;for(auto v:audio)peak=std::max(peak,std::abs(v));
    ay::wav(dest,audio,rate);
    if(!opt.save.empty())write_patch(opt.save,encode(st));
    std::cout<<source.api().name<<" -> "<<insert.api().name<<": "<<duration
             <<" stereo frames at "<<rate<<" Hz; peak "<<peak<<(peak==0?" (silent)":"")<<'\n';
}
}
int main(int argc,char** argv) try {
    using namespace ayaori::sdk;
    std::string_view command=argc>1?argv[1]:"";
    if(command=="list" && argc==3){
        for(const auto& item:catalog(argv[2]))
            std::cout<<reason(item.status)<<'\t'<<item.meta.id<<'\t'<<item.meta.version<<'\t'
                     <<item.meta.role<<'\t'<<item.meta.name<<'\t'<<item.meta.vendor<<'\n';
    } else if(command=="probe" && argc==4){
        Module module({argv[2],argv[3]});Instance device(module,rate);
        const auto& api=module.api();
        std::cout<<api.id<<" "<<api.version<<" "<<api.inputs<<" -> "<<api.outputs
                 <<" media="<<bool(api.flags&AY_MEDIA_V2)<<" MIDI="<<bool(api.flags&AY_MIDI_V2)<<'\n';
        for(uint32_t i=0;i<api.parameter_count;i++) {
            const auto& p=api.parameters[i];
            std::cout<<p.id<<' '<<p.name<<" = "<<device.get(p.id)<<" ["<<p.minimum<<", "<<p.maximum<<"]"
                     <<((p.flags&AY_AUTOMATE)?" auto":"")<<'\n';
        }
    } else if(command=="render" && argc>=7)render(argc,argv);
    else if(command=="import" && argc==4){
        MediaStore store(argv[2]);std::cout<<store.import_file(argv[3]).get()->key()<<'\n';
    } else {std::cout<<usage;return command=="--help"?0:2;}
    return 0;
} catch(const std::exception& e){std::cerr<<"ayplug: "<<e.what()<<'\n';return 1;}
