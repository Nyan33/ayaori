// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include "desktop/monitor.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

int main(){
    using namespace ayaori;
    using ui::Monitor;
    auto s=demo();s.master=47;s.tracks[0].balance=3;s.tracks[2].balance=86;
    s.create(Tempo);s.automation.back().keys={{0,87,false},{SongTicks,173,true}};
    s.create({Param::Gain,3});s.automation.back().keys={{0,32,false},{SongTicks,94,true}};
    auto plan=compile(s);
    std::array<float,Monitor::Block*2> master{},plain{},individual{},tap[3];
    for(int count:{17,127,256,512})for(int start:{0,2803,plan.frames-111,plan.frames*2-3}){
        renderBuses(plan,start,count,master.data(),{tap[0].data(),tap[1].data(),tap[2].data()},true);
        render(plan,start,count,plain.data(),true);
        if(!std::equal(master.begin(),master.begin()+2*count,plain.begin()))return 1;
        for(int track=0;track<3;track++){
            int pos=start%plan.frames,first=std::min(count,plan.frames-pos);
            renderTrack(plan,track,pos,first,individual.data());
            if(first<count)renderTrack(plan,track,0,count-first,individual.data()+first*2);
            if(!std::equal(individual.begin(),individual.begin()+2*count,tap[track].begin()))return 2;
        }
    }
    Monitor m;
    for(int i=0;i<100;++i){
        std::fill_n(tap[0].data(),1024,i*.01f);
        m.push(0,{tap[0].data(),tap[1].data(),tap[2].data(),master.data()},512);
    }
    unsigned seen=0;bool valid=true;
    m.drain([&](auto& p){valid&=p.bus==0 && p.frames==512 && p.samples[0]==seen*.01f;++seen;});
    if(!valid || seen!=Monitor::Slots || m.peak[0]!=99000)return 3;
    m.push(3,{tap[0].data(),tap[1].data(),tap[2].data(),master.data()},127);
    m.drain([&](auto& p){valid&=p.bus==3 && p.frames==127 && p.samples[12]==master[12];++seen;});
    if(!valid || seen!=Monitor::Slots+1)return 4;
    std::puts("Metered playback: exact mix and track taps, wrap boundaries and bounded overflow OK");
}
