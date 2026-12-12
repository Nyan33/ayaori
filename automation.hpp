// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <vector>

namespace ayaori {
// Stable wire IDs, never control indices. Owner 0 = song, 1..3 = track ID.
// Reserve new IDs for future devices; do not pretend to support unknown targets.
enum class Param : int { Tempo=1, Gain=2, Mute=3, MorphA=101, MorphB=102, Blend=103, Cutoff=104,
                         Macro1=105,Macro2=106,Macro3=107,Macro4=108 };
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
struct Target {
    Param param;
    int owner;
    bool operator==(const Target&) const = default;
};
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
    bool operator==(const Key&) const = default;
};
struct Automation {
    int id;
    Target target;
    std::vector<Key> keys;
    bool valid() const;
    double at(int tick) const;
    bool operator==(const Automation&) const = default;
};
struct Song;
struct ClockMap {
    int bpm=120, rate=48000;
    std::vector<int> boundaries; // Empty in constant-tempo sessions.
    int frame(int tick) const noexcept;
    int tick(int frame) const noexcept;
};
ClockMap timeline(const Song&,int rate);
struct GainTick { int first; float gain, slope; };
using GainMap=std::vector<GainTick>;
struct ControlTick {int first;double value,slope;};
using MotionMap=std::vector<ControlTick>;
using KinuControls=std::array<MotionMap,KinuParams.size()>;
KinuControls controls(const Song&,int trackIndex,const ClockMap&);
GainMap levels(const Song&, int trackIndex, const ClockMap&);
}
