// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ayaori {
const Descriptor* describe(Target t) {
    for (auto& d : Registry) {
        if (d.param == t.param && (d.global ? t.owner==0 : t.owner>=1 && t.owner<=3))
            return &d;
    }
    return nullptr;
}
bool Automation::valid() const {
    const auto* d=describe(target);
    if (!d || keys.size()<2 || keys.size()>256 ||
        keys.front().tick!=0 || keys.back().tick!=SongTicks) return false;
    int previous=-1;
    for (auto& k : keys) {
        if (k.tick<=previous || k.value<d->min || k.value>d->max || (d->stepped && !k.hold))
            return false;
        previous=k.tick;
    }
    return true;
}
static const Key& keyAt(const Automation& a,int tick) {
    const auto it=std::upper_bound(a.keys.begin(),a.keys.end(),std::max(tick,0),
        [](int tick,const Key& k){return tick<k.tick;});
    return *(it-1);
}
double Automation::at(int tick) const {
    tick=std::clamp(tick,0,SongTicks);
    const auto& a=keyAt(*this,tick);
    if (a.hold || a.tick==tick) return a.value;
    const auto& b=*(&a+1);
    return a.value+double(b.value-a.value)*(tick-a.tick)/(b.tick-a.tick);
}
const Automation* Song::find(Target t) const {
    for (auto& a : automation) if (a.target==t) return &a;
    return nullptr;
}
int Song::value(Target t,int tick) const {
    if (!describe(t)) throw std::invalid_argument("Unsupported automation target");
    if (auto* a=find(t)) return int(std::lround(a->at(tick)));
    if (t==Tempo) return bpm;
    if(isKinu(t.param)){
        auto& preset=rack.instruments[t.owner-1].kinu;
        if(!preset)throw std::invalid_argument("No synthesizer on this track");
        if(t.param==Param::MorphA)return preset->morphA;
        if(t.param==Param::MorphB)return preset->morphB;
        if(t.param==Param::Cutoff)return preset->cutoff;
        if(isMacro(t.param))return preset->macro[int(t.param)-int(Param::Macro1)];
        return preset->blend;
    }
    return t.param==Param::Gain ? tracks[t.owner-1].gain : int(tracks[t.owner-1].mute);
}
bool Song::create(Target t) {
    const auto* d=describe(t);
    if (!d || find(t) || nextId>=1000000000) return false;
    if(isKinu(t.param)&&!rack.instruments[t.owner-1].kinu)return false;
    const int v=value(t,0);
    automation.push_back({nextId++,t,{{0,v,d->stepped},{SongTicks,v,d->stepped}}});
    return true;
}
int ClockMap::frame(int tick) const noexcept {
    tick=std::clamp(tick,0,SongTicks);
    return boundaries.empty()?frameAt(tick,bpm,rate):boundaries[tick];
}
int ClockMap::tick(int pos) const noexcept {
    pos=std::max(pos,0);
    if (!boundaries.empty())
        return int(std::upper_bound(boundaries.begin(),boundaries.end(),pos)-boundaries.begin())-1;
    int t=int(std::min<int64_t>(SongTicks,int64_t(pos)*bpm*PPQ/(60*rate)));
    return t<SongTicks && frame(t+1)<=pos ? t+1 : t;
}
ClockMap timeline(const Song& s,int rate) {
    ClockMap result{s.bpm,rate,{}};
    const auto* a=s.find(Tempo);
    if (!a) return result;
    result.boundaries.resize(SongTicks+1);
    // BPM ramps are linear in musical time. Integrate 60 / BPM in each
    // segment and round only absolute sample positions, not individual ticks.
    double origin=0;
    for (size_t j=1;j<a->keys.size();++j) {
        auto from=a->keys[j-1], to=a->keys[j];
        const double slope=from.hold?0.:double(to.value-from.value)/(to.tick-from.tick);
        double frames=origin;
        for (int tick=from.tick+1;tick<=to.tick;++tick) {
            double delta=tick-from.tick;
            double beats=slope==0 ? delta/from.value : std::log1p(slope*delta/from.value)/slope;
            frames=origin+60.*rate/PPQ*beats;
            result.boundaries[tick]=int(std::lround(frames));
        }
        origin=frames;
    }
    return result;
}
KinuControls controls(const Song& s,int track,const ClockMap& clock){
    KinuControls result{};
    for(size_t n=0;n<KinuParams.size();++n){
        auto* clip=s.find({KinuParams[n],track+1});
        if(!clip)continue;
        auto& out=result[n];out.reserve(SongTicks+1);
        for(int tick=0;tick<SongTicks;++tick){
            const int first=clock.frame(tick);
            const double value=clip->at(tick);
            const double delta=keyAt(*clip,tick).hold?0.:clip->at(tick+1)-value;
            out.push_back({first,value,delta/(clock.frame(tick+1)-first)});
        }
        out.push_back({clock.frame(SongTicks),clip->at(SongTicks),0.});
    }
    return result;
}
GainMap levels(const Song& s,int t,const ClockMap& clock) {
    const auto* gain=s.find({Param::Gain,t+1});
    const auto* mute=s.find({Param::Mute,t+1});
    if (!gain && !mute) return {};
    GainMap map; map.reserve(SongTicks+1);
    for (int tick=0;tick<SongTicks;++tick) {
        const int frame=clock.frame(tick);
        double v=gain?gain->at(tick):s.tracks[t].gain;
        double delta=gain && !keyAt(*gain,tick).hold?gain->at(tick+1)-v:0.;
        if (mute && mute->at(tick)!=0) v=delta=0;
        map.push_back({frame,float(v*.01),float(delta*.01/(clock.frame(tick+1)-frame))});
    }
    map.push_back({clock.frame(SongTicks),0,0});
    return map;
}
}
