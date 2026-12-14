// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../../engine.hpp"

namespace ayaori::devices {
// Lanes are allocated and scheduled by prepare(). The render thread only
// reads a bounded number of already-ordered, non-overlapping note spans.
class KinuPlayer {
    struct Voice {
        int first,off,end,silence;
        double hz,gain;
        std::shared_ptr<const PitchCurve> expression;
        double velocity,key;
        std::array<double,KinuMacros> onset{};
    };
    KinuSignal signal;
    KinuPatch patch;
    int rate=0;
    std::vector<std::vector<Voice>> lanes;
    void mix(const Voice&,const GainMap&,const KinuControls&,const ClockMap&,int,int,float*) const noexcept;
public:
    static constexpr int Polyphony=24;
    void prepare(const Plan&,int track);
    void render(const GainMap&,const KinuControls&,const ClockMap&,int first,int frames,float* stereo) const noexcept;
};
} // namespace ayaori::devices
