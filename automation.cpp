// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ayaori {
const Descriptor* describe(Target t) {
    if(bound(t)){
        static constexpr Descriptor continuous{Param::Bound,L"Parameter",0,ControlScale,true,false};
        static constexpr Descriptor discrete{Param::Switch,L"Switch",0,ControlScale,true,true};
        if(t.owner || t.key.bus()<0 || t.key.orphan<0)return nullptr;
        return t.param==Param::Switch ? &discrete : &continuous;
    }
    if(t.key!=ControlKey{})return nullptr;
    for (auto& d : Registry) {
        if (d.param == t.param && (d.global ? t.owner==0 : t.owner>=1 && t.owner<=devices::Master))
            return &d;
    }
    return nullptr;
}
bool Automation::valid() const {
    const auto* d=describe(target);
    if (!d || keys.size()<2 || keys.size()>256 ||
        first<0 || first>=end || end>MaxSongTicks || first%Step || end%Step ||
        lane < -1 || lane>=devices::Master || keys.front().tick!=first || keys.back().tick!=end) return false;
    if(bound(target)){
        if(!info.valid() || (info.steps>0)!=d->stepped || (target.key.orphan && lane!=-1))return false;
    }else if(info!=ControlInfo{})return false;
    int previous=-1;
    for (auto& k : keys) {
        if (k.tick<=previous || k.value<d->min || k.value>d->max || (d->stepped && !k.hold))
            return false;
        if(k.tension && (k.hold || k.tick==end || k.tension < -100 || k.tension>100))return false;
        if(bound(target) && d->stepped && info.encode(info.native(k.value))!=k.value)return false;
        previous=k.tick;
    }
    return true;
}
bool Automation::reposition(int start,int finish,int row) {
    if(!valid() || !Cycle{start,finish}.valid() || row < -1 || row>=devices::Master)return false;
    auto draft=*this;
    for(auto& key:draft.keys) {
        const auto relative=int64_t(key.tick-first)*(finish-start);
        key.tick=start+int((relative+(end-first)/2)/(end-first));
    }
    draft.first=start;draft.end=finish;draft.lane=row;
    if(!draft.valid())return false; // Never merge or discard fine points on shrink.
    *this=std::move(draft);
    return true;
}
static const Key& keyAt(const Automation& a,int tick) {
    const auto it=std::upper_bound(a.keys.begin(),a.keys.end(),std::max(tick,0),
        [](int tick,const Key& k){return tick<k.tick;});
    return *(it-1);
}
double Automation::at(int tick) const {
    tick=std::clamp(tick,first,end);
    const auto& a=keyAt(*this,tick);
    if (a.hold || a.tick==tick) return a.value;
    const auto& b=*(&a+1);
    if(a.tension)return a.value+(b.value-a.value)*a.progress(double(tick-a.tick)/(b.tick-a.tick));
    return a.value+double(b.value-a.value)*(tick-a.tick)/(b.tick-a.tick);
}
const Automation* Song::find(Target t) const {
    for (auto& a : automation) if (a.target==t) return &a;
    return nullptr;
}
const Automation* Song::clipById(int id) const {
    for(const auto& clip:automation)if(clip.id==id)return &clip;
    return nullptr;
}
bool Song::accepts(const Automation& proposal) const {
    if(!proposal.valid())return false;
    if(bound(proposal.target) && !validControl(proposal))return false;
    if(proposal.lane>=0 && !tracks[proposal.lane].active)return false;
    if(proposal.target.owner && !tracks[proposal.target.owner-1].active)return false;
    for(const auto& other:automation)
        if(other.id!=proposal.id && other.target==proposal.target &&
           proposal.first<other.end && other.first<proposal.end)return false;
    return true;
}
int Song::value(Target t,int tick) const {
    const Automation* latest=nullptr;
    for(const auto& clip:automation)
        if(clip.target==t && clip.first<=tick && (!latest || latest->first<clip.first))latest=&clip;
    return latest?int(std::lround(latest->at(tick))):baseValue(t);
}
int Song::baseValue(Target t) const {
    if (!describe(t)) throw std::invalid_argument("Unsupported automation target");
    if (t==Tempo) return bpm;
    if(bound(t)){
        auto entry=control(t.key);
        if(!entry)throw std::invalid_argument("No control on this channel");
        return entry->encode(entry->initial);
    }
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
// Render-time control data only, compiled off the audio thread. Adjacent clips
// can have different values on the same boundary. A pair of equal-time knots
// preserves both the preceding ramp's limit and the next clip's first sample.
std::optional<Automation> Song::envelope(Target t,int horizon) const {
    std::vector<const Automation*> parts;
    for(const auto& clip:automation)if(clip.target==t)parts.push_back(&clip);
    if(parts.empty())return std::nullopt;
    std::sort(parts.begin(),parts.end(),[](auto* a,auto* b){return a->first<b->first;});
    Automation result{0,t,{}};
    auto& keys=result.keys;
    if(parts.front()->first>0)keys.push_back({0,baseValue(t),true});
    for(auto* clip:parts){
        if(!keys.empty())keys.back().hold=true;
        keys.insert(keys.end(),clip->keys.begin(),clip->keys.end());
    }
    result.end=horizon?horizon:endTick();
    if(keys.back().tick<result.end){
        keys.back().hold=true;
        keys.push_back({result.end,keys.back().value,true});
    }
    return result;
}
int Song::place(Target t,int first,int end,int lane){
    const auto* d=describe(t);
    if(!d || nextId>=1000000000 || automation.size()>=MaxPlaylistClips ||
       (isKinu(t.param)&&!rack.instruments[t.owner-1].kinu))return 0;
    if(bound(t)){
        const auto info=control(t.key);
        if(!info || t.key.orphan || (info->steps>0)!=d->stepped)return 0;
        return placeControl(t.key,*info,first,end,lane);
    }
    const int v=value(t,first);
    Automation clip{nextId,t,{{first,v,d->stepped},{end,v,d->stepped}},first,end,lane};
    if(!accepts(clip))return 0;
    automation.push_back(std::move(clip));
    return nextId++;
}
bool Song::create(Target t) {
    return !find(t) && place(t,0,endTick(),-1)!=0;
}
double TempoSegment::at(int t,int rate) const noexcept {
    const double delta=t-tick;
    const double beats=slope==0 ? delta/bpm : std::log1p(slope*delta/bpm)/slope;
    return origin+60.*rate/PPQ*beats;
}
int ClockMap::frame(int tick) const noexcept {
    tick=std::clamp(tick,0,endTick);
    if(boundaries.empty())return frameAt(tick,bpm,rate);
    const auto it=std::upper_bound(boundaries.begin(),boundaries.end(),tick,
        [](int t,const TempoSegment& k){return t<k.tick;});
    return int(std::lround(std::prev(it)->at(tick,rate)));
}
int ClockMap::tick(int pos) const noexcept {
    pos=std::max(pos,0);
    if(boundaries.empty()){
        int t=int(std::min<int64_t>(endTick,int64_t(pos)*bpm*PPQ/(60*rate)));
        return t<endTick && frame(t+1)<=pos ? t+1 : t;
    }
    if(pos>=frame(endTick))return endTick;
    const auto it=std::upper_bound(boundaries.begin(),boundaries.end(),pos,
        [](int p,const TempoSegment& k){return p<k.frame;});
    const auto& k=*std::prev(it);
    const double beats=(pos-k.origin)*PPQ/(60.*rate);
    const double delta=k.slope==0 ? beats*k.bpm : k.bpm*std::expm1(beats*k.slope)/k.slope;
    // The musical inverse is continuous but sample boundaries are rounded.
    // One adjacent tick suffices even at 8 kHz and 200 BPM (>2 frames/tick).
    const int t=std::clamp(k.tick+int(delta),k.tick,endTick-1);
    if(frame(t)>pos)return t-1;
    return frame(t+1)<=pos ? t+1 : t;
}
ClockMap timeline(const Song& s,int rate,int minimumTicks) {
    if(rate<8000 || rate>192000 || minimumTicks<0 || minimumTicks>MaxSongTicks)
        throw std::invalid_argument("Invalid clock horizon or rate");
    return timelineRange(s,rate,std::max({s.endTick(),minimumTicks,s.cycle.end}));
}
ClockMap timelineRange(const Song& s,int rate,int horizon){
    if(rate<8000 || rate>192000 || horizon<1 || horizon>MaxSongTicks)
        throw std::invalid_argument("Invalid clock horizon or rate");
    ClockMap result{s.bpm,rate,{},horizon};
    auto a=s.envelope(Tempo,horizon);
    if (!a) return result;
    if(a->end<result.endTick) {
        a->keys.back().hold=true;
        a->keys.push_back({result.endTick,a->keys.back().value,true});
    }
    result.boundaries.reserve(a->keys.size()-1);
    // BPM ramps are linear in musical time. Integrate 60 / BPM in each
    // segment and round only absolute sample positions, not individual ticks.
    double origin=0;
    for (size_t j=1;j<a->keys.size();++j) {
        auto from=a->keys[j-1], to=a->keys[j];
        if(from.tick==to.tick)continue;
        // Preserve the clock's closed-form inverse. Subdivide only bent
        // ramps; the MIDI writer consumes these same clock segments.
        const int length=to.tick-from.tick;
        const int pieces=from.tension && from.value!=to.value?std::min(length,48):1;
        double bpm=from.value;
        int start=from.tick;
        for(int i=1;i<=pieces;++i){
            const int tick=from.tick+length*i/pieces;
            const double next=from.hold?bpm:from.value+(to.value-from.value)*from.progress(double(tick-from.tick)/length);
            TempoSegment k{start,int(std::lround(origin)),origin,bpm,(next-bpm)/(tick-start)};
            result.boundaries.push_back(k);
            origin=k.at(tick,rate);bpm=next;start=tick;
        }
    }
    return result;
}
static ControlTick sample(const std::vector<Key>& keys,int tick) noexcept {
    const auto after=std::upper_bound(keys.begin(),keys.end(),tick,
        [](int t,const Key& k){return t<k.tick;});
    if(after==keys.begin())return {};
    const auto& from=*std::prev(after);
    if(from.hold || after==keys.end())return {double(from.value),0.};
    const double change=after->value-from.value;
    const int span=after->tick-from.tick;
    if(from.tension){
        const auto initial=from.progress(double(tick-from.tick)/span);
        const auto next=from.progress(double(tick-from.tick+1)/span);
        return {from.value+change*initial,change*(next-initial)};
    }
    return {from.value+change*(tick-from.tick)/span,change/span};
}
ControlTick MotionMap::operator[](int tick) const noexcept {
    return sample(keys,tick);
}
GainTick GainMap::operator[](int tick) const noexcept {
    if(!mute.empty() && sample(mute,tick).value!=0)return {};
    const auto [value,delta]=gain.empty()?ControlTick{double(base),0.}:sample(gain,tick);
    return {float(value*.01),delta*.01};
}
KinuControls controls(const Song& s,int track,const ClockMap&){
    KinuControls result{};
    for(size_t n=0;n<KinuParams.size();++n)
        if(auto clip=s.envelope({KinuParams[n],track+1}))
            result[n].keys=std::move(clip->keys);
    return result;
}
GainMap levels(const Song& s,int t,const ClockMap&) {
    GainMap map;
    map.base=s.tracks[t].gain;
    if(auto gain=s.envelope({Param::Gain,t+1}))map.gain=std::move(gain->keys);
    if(auto mute=s.envelope({Param::Mute,t+1}))map.mute=std::move(mute->keys);
    return map;
}
}
