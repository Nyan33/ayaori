// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "sampler.hpp"

namespace ayaori::devices {

constexpr int Block = 256;

struct Meters {
    struct Bus {
        float left{}, right{}, reductionDb{}, limitDb{};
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
    // Transfer compatible delay/reverb storage and envelope memories
    // from a retired stream at its next contiguous frame.
    void continueFrom(Player& old, int position) noexcept;
    void render(const Plan& plan, int position, int frames, float* stereo,
                bool loop = false) noexcept;
    const Meters& meters() const noexcept { return levels; }
private:
    void process(const Plan& plan, int position, int frames, float* out) noexcept;
    std::array<float, 2 * Block> scratch{};
    std::array<Sampler, Master> sampler;
    struct Chain {
        Trim trim;
        Eq eq;
        Echo echo;
        Room room;
        Comp comp;
        void prepare(const Bus&, const Plan&);
        void reset() noexcept;
        bool active() const noexcept;
        void process(const ClockMap&, float*, int, int, Meters::Bus&) noexcept;
    };
    std::array<Chain, Master + 1> chain;
    void resetChains() noexcept;
    bool dryTracks = true;
    Guard guard;
    Meters levels;
    int next = -1;
};

// Build entirely off-thread, hand off as a single unit. One stream per
// playback/export; the plan and all its samples outlive the processing state.
struct Stream {
    const Plan plan;
    Player player;
    explicit Stream(const Song& song, int rate = Rate) : plan(compile(song,rate)), player(plan) {}
    // Map the clock phase and transfer tails; the old stream is consumed.
    int continueFrom(Stream& old, int position) noexcept;
    void render(int position, int frames, float* stereo, bool loop = false) noexcept {
        player.render(plan,position,frames,stereo,loop);
    }
};

// A short, prepared note for the editor. Construct and retire on the UI
// thread. Addition is bounded to the requested span on the output worker.
struct Cue {
    std::vector<float> audio;
    Cue(const Song&, int track, int pitch, int velocity, int rate = Rate);
    void add(int age, int frames, float* stereo) const noexcept;
};

} // namespace ayaori::devices
