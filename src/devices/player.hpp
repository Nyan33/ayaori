// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "sampler.hpp"
#include "kinu_player.hpp"
#include "kinu_fx_dsp.hpp"
#include "fx_dsp.hpp"

namespace ayaori::devices {

struct Meters {
    using Bus = BusMeter;
    // Linear peak over the most recent render call (not a loudness meter).
    std::array<Bus, BusCount> bus{};
};

// A single-owner, mutable stream processor. Construct off the audio thread.
// The Plan passed to render() must be the one used for construction.
class Player {
public:
    explicit Player(const Plan& plan,bool inputOnly=false);
    // A separate prepared monitor graph handles unscheduled VST and AyPlug keys
    // while transport is stopped. It never advances a song or borrows tails.
    void monitor(const Plan&,int track,int position,const float* input,int frames,
                 float* stereo,unsigned session) noexcept;
    void reset() noexcept;
    // Transfer compatible delay/reverb storage and envelope memories
    // from a retired stream at its next contiguous frame.
    void continueFrom(Player& old, int position) noexcept;
    void render(const Plan& plan, int position, int frames, float* stereo,
                bool loop = false, std::array<float*,Master> taps = {},
                std::array<float*,MaxBuses> busTaps = {}) noexcept;
    // For a real-time sink use at most one callback's budget for warm-up.
    // Return this many silent frames, then render the rest at the SAME
    // position. Direct/offline render() drains startup delay synchronously.
    int prime(const Plan&,int position,int budget,bool loop=false) noexcept;
    int latencyFrames() const noexcept { return latency; }
    const Meters& meters() const noexcept { return levels; }
private:
    void process(const Plan& plan, int position, int frames, float* out,
                 std::array<float*,Master> taps, std::array<float*,MaxBuses> busTaps) noexcept;
    using Destinations=std::array<float*,MaxBuses+1>;
    Destinations clearSums(float* out,int frames) noexcept;
    void finishMix(const Plan&,int position,int frames,const Destinations&,
                   const MidiBlock*,std::array<float*,MaxBuses> taps) noexcept;
    unsigned monitorSession{};
    std::array<float, 2 * Block> scratch{};
    RackRows<Sampler, Master> sampler;
    RackRows<KinuPlayer, Master> kinu;
    RackRows<KinuChain, Master> instrumentFx;
    RackRows<FxChain, BusCount> chain;
    std::vector<std::array<float,2*Block>> sums;
    std::array<int,MaxBuses> order{};
    std::array<int,BusCount> upstream{};
    int groupCount{};
    // Multiple read heads on one preallocated line per source align every
    // converging path, not just the direct send to Master. Taps read the
    // post-fader signal, delayed until it would be heard after Master FX.
    struct Alignment {
        std::vector<float> line;
        std::size_t cursor{},available{};
        struct Send { int index; std::size_t lag; };
        std::array<Send,MaxBuses+1> sends{};
        int count{};
        void route(const float* audio,int frames,float* tap,Meters::Bus&,
                   const Destinations&) noexcept;
    };
    std::array<Alignment,BusCount> alignment;
    std::array<int,BusCount> topology{};
    std::vector<std::pair<int,int>> delayedSlots;
    std::vector<int> receivers;
    MidiSchedule gates; // immutable control-side snapshot for legato handoff
    std::optional<MidiBlock> midi;
    std::array<float,2*Block> warm{};
    Plan::Range bounds{};
    int trackLag{},latency{},input{},history{},rate{};
    bool looping{},chase=true;
    int quantum(int remaining) const noexcept;
    void resetChains() noexcept;
    bool dryTracks = true;
    Meters levels;
    int next = -1;
};

// Build entirely off-thread, hand off as a single unit. One stream per
// playback/export; the plan and all its samples outlive the processing state.
struct Stream {
    const Plan plan;
    Player player;
    explicit Stream(const Song& song, int rate = Rate, int minimumTicks = 0)
        : plan(compile(song,rate,minimumTicks)), player(plan) {}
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
