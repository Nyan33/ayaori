// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include <algorithm>
#include <cstdint>

namespace ayaori {
int Signature::beatTicks() const noexcept{return denominator?4*PPQ/denominator:0;}
bool Meter::valid() const noexcept {
    if(points.empty() || points.size()>MaxSignatures || points.front().tick!=0)return false;
    int previous=-1;
    for(auto m:points){
        if(m.tick<=previous || m.tick>=MaxSongTicks || m.tick%Step ||
           m.numerator<1 || m.numerator>32 || m.denominator<1 || m.denominator>16 ||
           (m.denominator & (m.denominator-1)))return false;
        previous=m.tick;
    }
    return true;
}
const Signature& Meter::at(int t) const noexcept {
    auto it=std::upper_bound(points.begin(),points.end(),std::max(0,t),[](int tick,auto m){return tick<m.tick;});
    return *std::prev(it);
}
static int bars(const Signature& from,const Signature& to) noexcept {
    return (to.tick-from.tick+from.barTicks()-1)/from.barTicks();
}
Position Meter::position(int t) const noexcept {
    t=std::clamp(t,0,MaxSongTicks);
    int bar=1;
    for(size_t i=0;i<points.size();++i){
        auto m=points[i];
        if(i+1<points.size() && points[i+1].tick<=t){bar+=bars(m,points[i+1]);continue;}
        auto delta=t-m.tick;
        return {bar+delta/m.barTicks(),1+(delta/m.beatTicks())%m.numerator,delta%m.beatTicks()};
    }
    return {};
}
int Meter::tick(Position p) const noexcept {
    if(p.bar<1 || p.beat<1 || p.part<0)return -1;
    int bar=1;
    for(size_t i=0;i<points.size();++i){
        auto m=points[i];
        int end=MaxSongTicks+1;
        if(i+1<points.size()){
            int next=bar+bars(m,points[i+1]);
            if(p.bar>=next){bar=next;continue;}
            end=points[i+1].tick;
        }
        if(p.beat>m.numerator || p.part>=m.beatTicks())return -1;
        int64_t tick=m.tick+int64_t(p.bar-bar)*m.barTicks()+(p.beat-1)*m.beatTicks()+p.part;
        return tick<end?int(tick):-1;
    }
    return -1;
}
bool Meter::set(Signature marker){
    Meter draft=*this;
    auto& p=draft.points;
    auto it=std::lower_bound(p.begin(),p.end(),marker.tick,[](auto m,int t){return m.tick<t;});
    if(it!=p.end() && it->tick==marker.tick)*it=marker;
    else p.insert(it,marker);
    if(!draft.valid())return false;
    points.swap(p);return true;
}
bool Meter::erase(int t){
    return t>0 && std::erase_if(points,[t](auto m){return m.tick==t;})!=0;
}
}
