// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_clip.hpp"

namespace ayaori {
// The editor and the renderer read this same resolved, frame-domain map.
// All indices refer to the unmodified lane order, not temporary time order.
struct FadeEdge {
    int frames=0;
    int partner=-1; // opposite edge of a regular automatic overlap
    bool smooth=false;
    int tension=0;
    float value(int distance) const noexcept;
};
struct FadeClip {
    AudioSpan span;
    std::array<FadeEdge,2> edge;
    int parent=-1;
    bool contained=false;
    float gain(int side,int frame) const noexcept {
        return edge[side].value(side ? span.end-1-frame : frame-span.first);
    }
};
struct FadeSlice {
    int first,end,count=0;
    std::array<int,MaxLaneVoices> active{};
};
using FadeLevels=std::array<float,MaxLaneVoices>;
struct LaneFades {
    std::vector<FadeClip> clips;
    std::vector<int> order;
    std::vector<FadeSlice> slices;
    int count=0;
    LaneFades(const Track&,const ClockMap&,bool automatic);
    FadeLevels levels(const FadeSlice&,int frame) const noexcept;
    float gain(int clip,int frame) const noexcept;
};
}
