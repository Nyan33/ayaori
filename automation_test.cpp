// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "project_assets.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace ayaori;
static void check(bool valid) {if(!valid) throw std::runtime_error("Automation check failed");}
static void checkBlocks(const Plan& p) {
    std::vector<float> ref(p.frames*2), other(ref.size());
    render(p,0,p.frames,ref.data());
    for (int size : {64,128,256,0}) {
        for(int pos=0;pos<p.frames;) {
            int n=std::min(p.frames-pos,size ? size : 1+pos%409);
            render(p,pos,n,other.data()+2*pos);
            pos+=n;
        }
        check(ref==other);
    }
    for (int tick=0;tick<=SongTicks;++tick) {
        int f=p.clock.frame(tick);
        check(p.clock.tick(f)==tick);
        if(tick) check(p.clock.tick(f-1)==tick-1);
    }
    int seek=p.clock.frame(7*Step+3);
    render(p,seek,512,other.data());
    check(std::equal(other.begin(),other.begin()+1024,ref.begin()+seek*2));
    render(p,p.frames-137,512,other.data(),true);
    check(std::equal(other.begin(),other.begin()+274,ref.end()-274));
    check(std::equal(other.begin()+274,other.begin()+1024,ref.begin()));
}
int main() {
    const auto old=readSong("v1.ayaori");
    check(old==demo() && old.automation.empty() && decode(encode(old))==old);
    auto flat=compile(old); check(flat.clock.boundaries.empty() && flat.gains[0].empty());
    History history;
    auto& song=history.song; song=old;
    check(song.create(Tempo) && !song.create(Tempo) && !song.create({Param::Gain,0}));
    check(song.create({Param::Gain,3}) && song.create({Param::Mute,3}));
    song.automation[0].keys={{0,120,true},{ClipTicks,80,true},{SongTicks,80,true}};
    song.automation[1].keys={{0,0,false},{2*Step,100,true},{SongTicks,100,true}};
    song.automation[2].keys={{0,0,true},{Step,1,true},{2*Step,0,true},{SongTicks,0,true}};
    check(history.commit(old)); const auto changed=song;
    check(history.undo() && song==old && history.redo() && song==changed);
    check(song.automation[1].at(Step)==50 && song.automation[2].at(Step-1)==0);
    check(decode(encode(song))==song);
    const auto stepped=compile(song);
    check(stepped.frames==20*Rate && stepped.clock.frame(ClipTicks)==8*Rate);
    auto bad=song; bad.automation[0].keys[1].tick=0; check(!bad.valid());
    bad=song; bad.automation[2].keys[1].hold=false; check(!bad.valid());
    bad=song; bad.automation[0].target={Param(999),0}; check(!bad.valid());
    bad=song; bad.automation[0].keys[1].value=0; check(!bad.valid());
    bad=song; bad.automation[1].target=Tempo; check(!bad.valid());
    song.automation[0].keys={{0,120,false},{SongTicks,180,false}};
    song.tracks[0].mute=song.tracks[1].mute=true;
    song.tracks[2].clips[0].notes={{24,0,2*Step,60,105},{25,2*Step,2*Step,60,88}};
    for(int rate : {44100,48000}) {
        auto plan=compile(song,rate);
        check(plan.frames==std::lround(32*std::log(1.5)*rate));
        check(plan.events[1].frame==plan.events[2].frame && !plan.events[1].on && plan.events[2].on);
        checkBlocks(plan);
        int start=plan.clock.frame(Step), finish=plan.clock.frame(2*Step);
        std::vector<float> block(2*(finish+128)); render(plan,0,finish+128,block.data());
        check(std::all_of(block.begin()+2*start,block.begin()+2*finish,[](float a){return a==0;}));
        check(*std::max_element(block.begin(),block.begin()+2*start)>.01f);
        check(*std::max_element(block.begin()+2*finish,block.end())>.01f);
        // Verify both linear interpolation and a hard mute on sustained audio.
        check(std::abs(plan.gains[2][Step/2].gain-.25f)<1e-6f);
    }
    // Zero tension keeps older files byte-compatible. A nonzero bend must
    // survive detaching a clip into the project browser and reopening.
    int schema=0;
    const auto linearWire=encode(song);
    check(decode(linearWire,&schema)==song && schema<18);
    const auto linear=song;
    song.automation[0].keys.front().tension=-60;
    song.automation[1].keys.front().tension=75;
    const auto bentWire=encode(song);
    check(decode(bentWire,&schema)==song && schema==18);
    check(encode(decode(bentWire))==bentWire);
    check(song.automation[1].at(Step)==80);
    check(song.value(Tempo,SongTicks/2)<150);
    const auto plan=compile(song);
    check(plan.frames>compile(linear).frames);
    // At Step the mute lane overrides the 80% gain target. Probe the
    // audible quarter of this bent segment as well as that exact boundary.
    check(std::abs(plan.gains[2][Step/2].gain-4.f/7.f)<1e-6f);
    check(plan.gains[2][Step].gain==0.f);
    checkBlocks(plan);
    auto corrupt=song;corrupt.automation[1].keys.front().tension=-101;check(!corrupt.valid());
    corrupt=song;corrupt.automation[1].keys.back().tension=1;check(!corrupt.valid());
    corrupt=song;corrupt.automation[2].keys.front().tension=50;check(!corrupt.valid());
    check(assets::detachAutomation(song,song.automation[1].id));
    song.automation[0].keys.front().tension=0;
    check(decode(encode(song),&schema)==song && schema==18);
    std::cout << "v1 migration, ownership, ramp, mute, seek, loop, and partition checks passed\n";
}
