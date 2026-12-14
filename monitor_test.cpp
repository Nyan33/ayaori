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
    // MaxTracks and Master share a numeric boundary, never a meter or a gain lane.
    constexpr int last=MaxTracks-1;
    if(!s.activate(last))return 5;
    s.tracks[last].clips[0].notes.push_back({s.nextId++,0,PPQ,74,120});
    if(!s.create({Param::Gain,last+1}))return 6;
    s.automation.back().keys={{0,74,false},{SongTicks,23,true}};
    auto plan=compile(s);
    using Block=std::array<float,Monitor::Block*2>;
    Block master{},plain{},individual{};
    std::array<Block,MaxTracks> tap{};
    std::array<float*,MaxTracks> output{};
    std::array<const float*,Monitor::Buses> sources{};
    for(int t=0;t<MaxTracks;++t)sources[t]=output[t]=tap[t].data();
    sources[devices::Master]=master.data();
    bool heardLast=false;
    for(int count:{17,127,256,512})for(int start:{0,2803,plan.frames-111,plan.frames*2-3}){
        renderBuses(plan,start,count,master.data(),output,true);
        render(plan,start,count,plain.data(),true);
        if(!std::equal(master.begin(),master.begin()+2*count,plain.begin()))return 1;
        heardLast|=std::any_of(tap[last].begin(),tap[last].begin()+2*count,[](float f){return std::abs(f)>1e-5f;});
        for(int track=0;track<MaxTracks;track++){
            int pos=start%plan.frames,first=std::min(count,plan.frames-pos);
            renderTrack(plan,track,pos,first,individual.data());
            if(first<count)renderTrack(plan,track,0,count-first,individual.data()+first*2);
            if(!std::equal(individual.begin(),individual.begin()+2*count,tap[track].begin()))return 2;
        }
    }
    if(!heardLast)return 7;
    Monitor m;
    for(int i=0;i<100;++i){
        std::fill_n(tap[0].data(),1024,i*.01f);
        m.push(0,sources,Monitor::Block);
    }
    unsigned seen=0;bool valid=true;
    m.drain([&](auto& p){valid&=p.bus==0 && p.frames==512 && p.samples[0]==seen*.01f;++seen;});
    if(!valid || seen!=Monitor::Slots || m.peak[0]!=99000)return 3;
    // A separate snapshot for the highest numbered track, even with holes.
    tap[last].fill(.25f);master.fill(.5f);
    m.peak[last*2]=0;m.peak[devices::Master*2]=0;
    m.push(last,sources,17);
    m.drain([&](auto& p){valid&=p.bus==last && p.frames==17 && p.samples[12]==.25f;});
    if(!valid || m.peak[last*2]!=25000 || m.peak[devices::Master*2]!=50000)return 8;
    m.push(devices::Master,sources,127);
    m.drain([&](auto& p){valid&=p.bus==devices::Master && p.frames==127 && p.samples[12]==master[12];++seen;});
    if(!valid || seen!=Monitor::Slots+1)return 4;
    std::puts("Metered playback: exact mix and track taps, wrap boundaries and bounded overflow OK");
}
