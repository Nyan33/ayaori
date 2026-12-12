// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "sampler.hpp"

namespace ayaori::devices {

constexpr int Block = 256;

struct Meters {
    struct Bus {
        float left{}, right{};
    };
    // Linear peak over the most recent render call (not a loudness meter).
    std::array<Bus, Master + 1> bus{};
};

// A single-owner, mutable stream processor. Construct off the audio thread.
// The Plan passed to render() must be the one used for construction.
class Player {
public:
    explicit Player(const Plan& plan);
    void reset() noexcept;
    void render(const Plan& plan, int position, int frames, float* stereo,
                bool loop = false) noexcept;
    const Meters& meters() const noexcept { return levels; }
private:
    void process(const Plan& plan, int position, int frames, float* out) noexcept;
    std::array<float, 2 * Block> scratch{};
    std::array<Sampler, Master> sampler;
    bool dryTracks = true;
    Meters levels;
    int next = -1;
};

} // namespace ayaori::devices
