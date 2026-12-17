// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "control_binding.hpp"
#include <array>
#include <vector>

namespace ayaori {
inline constexpr int PPQ = 960, Step = PPQ / 4, ClipTicks = 16 * PPQ;
// Concert MIDI numbers; the editor calls 12 C0, 60 C4. Sample root
// metadata has a separate, unchanged legacy range.
inline constexpr int LowestKey=12,HighestKey=107;
inline constexpr int SongTicks = 2 * ClipTicks; // original wire duration, initial workspace
// A safety bound on the signed frame address, not a preallocated timeline.
// At 60 BPM, even a 192 kHz session and its release tails fit in int.
inline constexpr int MaxSongTicks = 8192 * PPQ;
inline constexpr int MaxSignatures = 4096;
// Stable wire IDs, never control indices. Owner 0 = song, 1..3 (1..16 in schema 10) = track ID.
// Reserve new IDs for future devices; do not pretend to support unknown targets.
enum class Param : int { Tempo=1, Gain=2, Mute=3, MorphA=101, MorphB=102, Blend=103, Cutoff=104,
                         Macro1=105,Macro2=106,Macro3=107,Macro4=108, Bound=1000, Switch=1001 };
inline constexpr std::array KinuTargets{Param::MorphA,Param::MorphB,Param::Blend,Param::Cutoff};
inline constexpr std::array KinuParams{Param::MorphA,Param::MorphB,Param::Blend,Param::Cutoff,
                                       Param::Macro1,Param::Macro2,Param::Macro3,Param::Macro4};
inline constexpr bool isMacro(Param id){return id>=Param::Macro1&&id<=Param::Macro4;}
inline constexpr bool isKinu(Param id){
    for(auto p:KinuParams)if(p==id)return true;
    return false;
}
inline constexpr int LegacyAutomation=7+3*int(KinuTargets.size());
inline constexpr int MaxAutomation=7+3*int(KinuParams.size());
inline constexpr int MaxPlaylistClips=256;
struct Target {
    Param param;
    int owner;
    ControlKey key{};
    bool operator==(const Target&) const = default;
};
constexpr bool bound(Target t) noexcept {return t.param==Param::Bound || t.param==Param::Switch;}
constexpr Target controlTarget(ControlKey key,bool stepped=false) noexcept {
    return {stepped?Param::Switch:Param::Bound,0,key};
}
inline constexpr Target Tempo{Param::Tempo,0};
struct Descriptor {
    Param param;
    const wchar_t* name;
    int min, max;
    bool global, stepped;
};
inline constexpr std::array<Descriptor,11> Registry{{
    {Param::Tempo,L"Tempo (BPM)",60,200,true,false},
    {Param::Gain,L"Gain (%)",0,100,false,false},
    {Param::Mute,L"Mute (0 / 1)",0,1,false,true},
    {Param::MorphA,L"Morph A",0,100,false,false},
    {Param::MorphB,L"Morph B",0,100,false,false},
    {Param::Blend,L"Blend",0,100,false,false},
    {Param::Cutoff,L"Cutoff",40,18000,false,false},
    {Param::Macro1,L"Macro 1",0,100,false,false},
    {Param::Macro2,L"Macro 2",0,100,false,false},
    {Param::Macro3,L"Macro 3",0,100,false,false},
    {Param::Macro4,L"Macro 4",0,100,false,false},
}};
const Descriptor* describe(Target target);
struct Key {
    int tick, value;
    bool hold; // Outgoing segment. A held key changes at the next key, not before.
    int tension=0; // Outgoing bend: -100 late, 0 linear, +100 early.
    bool operator==(const Key&) const = default;
    // Rational easing has exact endpoints, no overshoot and no powers
    // in the render callback. Used by the graph and the musical clock too.
    double progress(double u) const noexcept {
        if(hold)return u<1.?0.:1.;
        if(tension<0)return u/(1.-tension*.04*(1.-u));
        if(tension>0)return u*(1.+tension*.04)/(1.+tension*.04*u);
        return u;
    }
};
struct Automation {
    int id;
    Target target;
    std::vector<Key> keys;
    // Absolute tick bounds. An omitted lane uses the parameter owner's row.
    int first=0, end=SongTicks, lane=-1;
    ControlInfo info{};
    bool reposition(int start,int finish,int row);
    bool valid() const;
    double at(int tick) const;
    bool operator==(const Automation&) const = default;
};
struct Song;
// One integral per tempo segment, independent of the distance between points.
// origin keeps fractional frames across ramps; frame is its rounded address.
struct TempoSegment {
    int tick,frame;
    double origin,bpm,slope;
    double at(int t,int rate) const noexcept;
    bool operator==(const TempoSegment&) const = default;
};
struct ClockMap {
    int bpm=120, rate=48000;
    std::vector<TempoSegment> boundaries; // Empty in constant-tempo sessions.
    int endTick=SongTicks;
    int frame(int tick) const noexcept;
    int tick(int frame) const noexcept;
};
// Explicit horizon avoids recursively deriving the song end from fixed-time audio.
ClockMap timelineRange(const Song&,int rate,int horizon);
ClockMap timeline(const Song&,int rate,int minimumTicks=0);
// Keep musical control points, never samples or per-tick rows for the gaps.
// delta is per tick. The cursor converts it to a per-sample slope using the
// very same rounded clock boundaries that MIDI, Delay and note starts use.
struct GainTick { float gain; double delta; };
struct GainMap {
    std::vector<Key> gain,mute;
    int base=100;
    bool empty() const noexcept { return gain.empty() && mute.empty(); }
    GainTick operator[](int tick) const noexcept;
};
struct ControlTick { double value,delta; };
struct MotionMap {
    std::vector<Key> keys;
    bool empty() const noexcept { return keys.empty(); }
    ControlTick operator[](int tick) const noexcept;
};
template<class Map,class Scalar> class AutomationCursor {
    const Map* lane=nullptr;
    const ClockMap* clock=nullptr;
    int tick=-1,first=0,next=0;
    Scalar value{},slope{};
public:
    AutomationCursor()=default;
    AutomationCursor(const Map& map,const ClockMap& time) noexcept
        : lane(map.empty()?nullptr:&map), clock(&time) {}
    explicit operator bool() const noexcept { return lane!=nullptr; }
    Scalar at(int frame) noexcept {
        if(frame>=next || frame<first) {
            if(tick>=0 && frame==next && tick<clock->endTick){
                ++tick;
                first=next;
            }else{
                tick=clock->tick(frame);
                first=clock->frame(tick);
            }
            next=clock->frame(tick+1);
            const auto [v,delta]=(*lane)[tick];
            value=v;
            slope=next>first ? Scalar(delta/(next-first)) : Scalar(0);
        }
        return value+(frame-first)*slope;
    }
};
using GainCursor=AutomationCursor<GainMap,float>;
using ControlCursor=AutomationCursor<MotionMap,double>;
// Prepared once per song snapshot. A 2048-bar curve with two points is
// still two points; controls keep no pointer back to a live UI instance.
struct PreparedControl {
    ControlKey key;
    ControlInfo info;
    MotionMap values;
    double at(const ClockMap& time,int frame) const noexcept {
        ControlCursor cursor(values,time);return info.native(cursor.at(frame));
    }
};
using ControlBank=std::vector<PreparedControl>;
using ControlBanks=std::array<ControlBank,devices::BusCount>;
ControlBanks prepareControls(const Song&);
using KinuControls=std::array<MotionMap,KinuParams.size()>;
KinuControls controls(const Song&,int trackIndex,const ClockMap&);
GainMap levels(const Song&, int trackIndex, const ClockMap&);
}
