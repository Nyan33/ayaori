// SPDX-License-Identifier: GPL-3.0-only
// Run only with an explicitly chosen ABI2 instrument, a matching independent
// SHA-256 and ID. Never execute scan results automatically.
#include "ay_runtime.hpp"
#include "../project.hpp"
#include "../export.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
#include <cmath>

using namespace ayaori;
namespace host=ui::native;
#define test(x) do{if(!(x))throw std::runtime_error("AYPLUG test line "+std::to_string(__LINE__)+": " #x);}while(false)

int main(int argc,char** argv)try{
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    test(argc==4);
    const auto pkg=host::inspect(args[1],args[2],args[3]);
    bool denied=false;
    try{(void)host::inspect(args[1],args[2],QString(64,'0'));}catch(const std::runtime_error&){denied=true;}
    test(denied);
    host::Program module(pkg);
    sdk::Instance init(*module.module,Rate);
    auto binding=module.binding(init.save());test(binding.valid());
    Song s;
    auto& t=s.tracks[0];t.ay.binding=std::make_shared<AyBinding>(binding);t.gain=100;
    auto& notes=t.clips[0].notes;
    if(binding.firstKey>=LowestKey){
        for(int i=binding.lastKey;i>=binding.firstKey;--i)notes.push_back({s.nextId++,0,Step,i,100});
        test(s.valid());
        auto silent=host::render(module,s,0,Rate);
        test(silent.stem->chunks.empty());
        notes.clear();
    }
    notes.push_back({s.nextId++,0,4*Step,60,106});
    if(binding.glide)notes.back().slides.push_back({Step,Step*2,62});
    if(binding.firstKey>=LowestKey)notes.push_back({s.nextId++,0,Step,binding.firstKey,80});
    notes.push_back({s.nextId++,4*Step,4*Step,48,110});
    if(binding.firstKey>=LowestKey)notes.push_back({s.nextId++,4*Step,Step,binding.firstKey+1,80});
    s.cycle={5*Step,7*Step};test(s.valid());
    auto text=encode(s);
    test(text.find(pkg.path.toStdString())==std::string::npos);
    int version=0;auto restored=decode(text,&version);
    test(version==15 && restored==s);
    if(binding.firstKey>=LowestKey){
        // A later held note must chase the most recent command, not the
        // latest default patch or a fresh note-on at the seek point.
        auto same=s;auto& tn=same.tracks[0].clips[0].notes;
        tn.back().pitch=binding.firstKey;
        const auto altered=host::render(module,same,0,Rate);
        const auto original=host::render(module,s,0,Rate);
        auto p=compile(s);std::array<float,4096> a{},b{};
        p.ayAudio[0]=original.stem;render(p,p.cycleFirst,2048,a.data(),false);
        p.ayAudio[0]=altered.stem;render(p,p.cycleFirst,2048,b.data(),false);
        test(a!=b);
        auto tied=s;auto& cn=tied.tracks[0].clips[0].notes;
        cn.push_back({tied.nextId++,4*Step,Step,binding.firstKey,80});
        auto expected=host::render(module,tied,0,Rate);
        p.ayAudio[0]=expected.stem;render(p,p.cycleFirst,2048,b.data(),false);test(a==b);
        auto distant=s;auto& placement=distant.tracks[0].placements[0];
        placement.first=32*4*960;placement.source=Step*8;placement.length=Step*16;
        distant.cycle={placement.first+Step*13,placement.first+Step*15};
        test(distant.valid());
        auto q=compile(distant);
        const auto timeline=host::sequence(distant,0,q.clock);
        test(timeline.size()==18 && timeline[1].id!=timeline[10].id);
        q.ayAudio[0]=host::render(module,distant,0,Rate).stem;
        test(q.ayAudio[0]->chunks.front().index*AyStem::Block>=Rate*60);
        render(q,q.cycleFirst,2048,b.data(),true);
        test(std::any_of(b.begin(),b.end(),[](float v){return std::abs(v)>0.0001f;}));
        std::printf("AYPLUG command changes PCM; coincident high command wins. Bar 33, repeat 2, frame %d; %zu chunks across %d frames.\n",q.cycleFirst,q.ayAudio[0]->chunks.size(),q.frames);
    }
    QTemporaryDir d;test(d.isValid());
    for(int rate:{44100,48000}){
        auto p=compile(restored,rate);
        auto events=host::sequence(s,0,p.clock);
        if(binding.firstKey>=LowestKey){
            test(events.front().value==binding.firstKey && events.at(1).value==60);
            auto it=std::find_if(events.begin(),events.end(),[&](const auto& e){return int(e.frame)==p.clock.frame(4*Step);});
            test(it!=events.end() && it->kind==AY_OFF && (it+1)->value==binding.firstKey+1 && (it+2)->value==48);
        }
        auto result=host::render(module,s,0,rate);
        if(binding.glide){
            // A standalone same-colour target must drive the actual module
            // exactly like the old attached bend. A target in a group with
            // no held voice must not attack or alter the first voice.
            auto grouped=s;
            auto& score=grouped.tracks[0].clips[0].notes;
            score.front().slides.clear();
            score.front().colorGroup=5;
            Note target{grouped.nextId++,Step,Step*2,62,100};
            target.slideNote=true;target.colorGroup=5;score.push_back(target);
            target.id=grouped.nextId++;target.colorGroup=15;target.pitch=55;
            score.push_back(target);
            int schema=0;grouped=decode(encode(grouped),&schema);
            test(schema==17);
            const auto sent=host::sequence(grouped,0,p.clock);
            test(sent.size()==events.size());
            for(size_t i=0;i<events.size();++i){
                const auto& a=events[i];const auto& b=sent[i];
                test(a.kind==b.kind && a.frame==b.frame && a.id==b.id && a.duration==b.duration);
                test(a.value==b.value && a.velocity==b.velocity && a.lane==b.lane);
            }
            const auto played=host::render(module,grouped,0,rate);
            test(played.stem->chunks.size()==result.stem->chunks.size());
            for(size_t i=0;i<played.stem->chunks.size();++i){
                const auto& a=played.stem->chunks[i];const auto& b=result.stem->chunks[i];
                test(a.index==b.index && a.pcm==b.pcm);
            }
            std::printf("AYPLUG independent groups: same bend and PCM, no stray rest attack at %d Hz.\n",rate);
        }
        auto fresh=host::render(module,restored,0,rate);
        test(!result.stem->chunks.empty() && result.stem->chunks.size()==fresh.stem->chunks.size());
        for(size_t i=0;i<result.stem->chunks.size();++i){
            const auto& a=result.stem->chunks[i];const auto& b=fresh.stem->chunks[i];
            test(a.index==b.index && a.pcm==b.pcm);
        }
        std::array<float,1024> scratch{},ref{};
        const int offset=p.cycleFirst+40;
        render(p,offset,512,scratch.data(),false);
        test(std::all_of(scratch.begin(),scratch.end(),[](float v){return !v;}));
        p.ayAudio[0]=result.stem;render(p,offset,512,ref.data(),false);
        test(std::any_of(ref.begin(),ref.end(),[](float v){return std::abs(v)>0.0001f;}));
        render(p,p.cycleEnd-91,512,scratch.data(),true);
        render(p,p.cycleEnd-91,91,ref.data(),false);
        render(p,p.cycleFirst,421,ref.data()+182,false);
        test(scratch==ref);
        auto wav=std::filesystem::path(d.path().toStdU16String())/"export.wav";
        ExportSpec spec;spec.rate=rate;
        bool failed=false;try{exportSong(s,wav,spec);}catch(const std::runtime_error&){failed=true;}
        test(failed && !std::filesystem::exists(wav));
        exportSong(s,wav,spec,nullptr,{},{},p.ayAudio);
        test(std::filesystem::file_size(wav)>size_t(p.frames)*4);
        std::filesystem::remove(wav);
        std::printf("AYPLUG native %s @%d: %d frames, %zu non-empty blocks, %zu complete snapshots, state %zu B, keys [%d..%d], glide=%d, events=%zu; reload, seek, loop, WAV OK\n",
            binding.id.c_str(),rate,p.frames,result.stem->chunks.size(),result.meters.size(),
            binding.state.size(),binding.firstKey,binding.lastKey,binding.glide,events.size());
    }
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
