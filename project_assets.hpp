// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"

namespace ayaori::assets {
// No new render path. A placed source is projected onto the existing A/B
// slots with unique event IDs. Unplaced sources never extend the transport.
struct Position {
    int track, slot;
    bool operator==(const Position&) const=default;
};
struct Pattern {
    int id, source;
    const Clip* clip;
    std::vector<Position> uses;
};
std::vector<Pattern> patterns(const Song&);
struct Audio {
    SamplePtr source;
    std::string label;
    int clips=0,samplers=0;
};
std::vector<Audio> recordings(const Song&);
bool sameSource(const SamplePtr&,const SamplePtr&);
bool needed(const Song&);
bool syncLinked(Song&,const Song& before);
bool detachPattern(Song&,int track,int slot,bool releasingTrack=false);
int duplicatePattern(Song&,int id);
int placePattern(Song&,int id,int track,int tick);
bool deletePattern(Song&,int id);
bool detachAutomation(Song&,int id);
bool placeAutomation(Song&,int id,int tick,int lane);
bool deleteAutomation(Song&,int id);
bool detachAudio(Song&,int track,int index);
bool deleteAudio(Song&,const SamplePtr&);
void rememberAudio(Song&,SampleSlot,const std::string& label);
void forgetRetained(Song&,const SamplePtr&);
} // namespace ayaori::assets
