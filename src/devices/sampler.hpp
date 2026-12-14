// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../../engine.hpp"

namespace ayaori::devices {

// Prepared on the control thread. Lanes don't overlap themselves; each seek
// is a bounded search rather than a replay of earlier note and loop events.
class Sampler {
public:
    void prepare(const Plan&, int track);
    void render(const GainMap&, const ClockMap&, int first, int frames, float* stereo) const noexcept;
    static constexpr int Polyphony = 64, LayerLimit = 8;
private:
    struct Voice {
        const SoundFont::Region* zone;
        int first, off, end;
        double step, left, right;
        int delay, attack, hold, decay, release;
        double sustain, atOff;
        std::shared_ptr<const PitchCurve> glide;
        double atDelay{};
        double envelope(int age) const noexcept;
        double cursor(int age, double phase) const noexcept;
        void mix(const SoundFont& font, GainCursor, int first, int frames,
                 float* stereo) const noexcept;
    };
    SoundFont::Ptr font;
    std::vector<std::vector<Voice>> lanes;
};
} // namespace ayaori::devices
