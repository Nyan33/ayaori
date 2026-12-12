// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <vector>

namespace ayaori {
// Stable wire IDs, never control indices. Owner 0 = song, 1..3 = track ID.
// Reserve new IDs for future devices; do not pretend to support unknown targets.
enum class Param : int { Tempo=1, Gain=2, Mute=3 };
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
inline constexpr std::array<Descriptor,3> Registry{{
    {Param::Tempo,L"Tempo (BPM)",60,200,true,false},
    {Param::Gain,L"Gain (%)",0,100,false,false},
    {Param::Mute,L"Mute (0 / 1)",0,1,false,true},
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
GainMap levels(const Song&, int trackIndex, const ClockMap&);
}
