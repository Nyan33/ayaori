// SPDX-License-Identifier: GPL-3.0-only
#include "audio.hpp"
#include "song.hpp"
#include "project.hpp"
using namespace qa;
static void test(const Module& m) {
    auto& api=*m.api;
    check(api.lane_count==5 || api.lane_count==10,"unexpected instrument");
    Instance s(m,48000);
    auto clean=render(s,18000,{on(0,60,0,1),on(0,69,2500,2)});
    api.reset(s.data);
    auto stale=render(s,18000,{on(0,60,0,1),on(0,69,2500,2),off(0,3000,1),glide(0,3100,500,40,1)});
    check(stale==clean,"stale gate affected replacement");
    check(std::abs(peak(stale,48000,440,5000)-440)<.65,"voice not replaced");
    api.reset(s.data);
    Events all;
    for(U i=0;i<api.lane_count;++i) all.push_back(on(i,float(48+i),0,i+1,.75f));
    all.push_back({8192,AY_PANIC,AY_GLOBAL,0,0,0,0,0});
    auto ensemble=render(s,12000,all);
    check(rms(ensemble,512,8192)>.01 && rms(ensemble,8192)==0,"panic");
    AyEvent extra=on(api.lane_count);
    float stereo[4]{1,1,1,1};
    check(api.render(s.data,stereo,2,&extra,1)==AY_INVALID && !stereo[0] && !stereo[3],"extra lane");
    Score score;
    auto first=score.note(0,60,1,0,5000);
    auto second=score.note(0,69,1,5000,10000);
    check(first!=second,"placement voice IDs");
    auto ties=std::move(score).finish();
    check(ties[1].kind==AY_OFF && ties[2].kind==AY_ON && ties[2].frame==ties[1].frame,"boundary ordering");
    Score dense;
    for(int i=0;i<200;i++) dense.automate(AY_GLOBAL,1,.5f,0);
    for(int i=0;i<200;i++) dense.automate(AY_GLOBAL,1,.6f,1);
    NativeSource streamed(m,48000,std::move(dense));
    check(streamed.render(stereo,2)==AY_OK,"dense events should split");
    auto impossible=[] {
        Score invalid;
        for(int i=0;i<257;i++) invalid.automate(AY_GLOBAL,1,0,8);
        return std::move(invalid).finish();
    };
    bool rejected=false;
    try{(void)impossible();} catch (const std::exception&){rejected=true;}
    check(rejected,"same-frame saturation");
    ayaori::History history;
    auto before=history.song;
    auto& song=history.song;
    song.tracks[0].clips[0].notes.push_back({song.nextId++,0,960,69,127});
    song.duplicate(0,0);
    check(song.create(ayaori::Tempo),"tempo");
    song.automation.back().keys={{0,120,false},{1920,160,true},{ayaori::SongTicks,160,true}};
    check(song.create({ayaori::Param::Mute,1}),"mute");
    song.automation.back().keys={{0,0,true},{480,1,true},{960,0,true},{ayaori::SongTicks,0,true}};
    check(history.commit(before) && history.undo() && history.redo(),"edit/undo/redo");
    auto recalled=ayaori::decode(ayaori::encode(song));
    auto map=ayaori::timeline(recalled,48000);
    auto state=s.save();
    SongRender bridge(m,recalled,0,0,48000,state);
    Audio pcm(2*bridge.length());
    for(U pos=0;pos<bridge.length();pos+=137)
        check(bridge.render(pcm.data()+2*pos,std::min(137u,bridge.length()-pos))==AY_OK,"song event");
    auto secondStart=map.frame(ayaori::ClipTicks);
    check(rms(pcm,1024,5000)>.005 && rms(pcm,map.frame(480),map.frame(960))==0,"session mute");
    check(rms(pcm,secondStart+1024,secondStart+8000)>.005,"second placement missing");
    bridge.restart();float block[512];
    check(bridge.render(block,256)==AY_OK && std::equal(block,block+512,pcm.begin()),"restart");
    std::cout<<api.name<<" "<<api.lane_count<<" channels; stale IDs ignored, undo/redo, tempo, mute and duplicate OK\n";
}
int main(int argc,char** argv){return run(argc,argv,test);}
