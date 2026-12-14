// SPDX-License-Identifier: GPL-3.0-only
#include "delay.hpp"
#include "../../engine.hpp"
#include <algorithm>
#include <cmath>

namespace ayaori::devices {

void Echo::prepare(const Delay& d, int rate) {
    settings = d;
    reset();
    // Tempo never falls below 60 BPM. Two taps of guard space cover
    // interpolation and separately rounded musical boundaries.
    const int limit = d.sync ? (d.ticks * rate + PPQ - 1) / PPQ
                             : (d.ms * rate + 999) / 1000;
    line.resize(d.enabled ? limit + 3 : 0);
}

void Echo::reserveTaps(int ticks,int ms,int rate) {
    // Pre-allocate the longest tap used by this automation, not the entire
    // song and never a resize in the audio callback.
    const int limit=std::max((ticks*rate+PPQ-1)/PPQ,(ms*rate+999)/1000);
    if(limit+3>int(line.size()))line.resize(limit+3);
}

Echo::Pair Echo::tap(double distance) const noexcept {
    const int before = int(distance);
    if (before > valid || before < 1) return {};
    int index = cursor - before;
    if (index < 0) index += int(line.size());
    const auto a = line[index];
    const auto b = before == valid ? Pair{} : line[index == 0 ? line.size() - 1 : index - 1];
    const float fraction = float(distance - before);
    return {std::lerp(a.l, b.l, fraction), std::lerp(a.r, b.r, fraction)};
}

void Echo::process(const ClockMap& clock, int first, int frames, float* data) noexcept {
    if (!active()) return;
    const auto& d = settings;
    const float dry = d.dry * .01f, wet = d.wet * .01f, feed = d.feedback * .01f;
    const double fixed = d.sync ? d.ticks * (60. * clock.rate) / (PPQ * clock.bpm)
                                : d.ms * (.001 * clock.rate);
    const bool ramp = d.sync && !clock.boundaries.empty();
    int tick = ramp ? clock.tick(first) : 0;
    int start = 0, end = 0, from = 0, to = 0;
    auto update = [&] {
        start = clock.frame(tick);
        end = clock.frame(tick+1);
        from = clock.frame(tick-d.ticks);
        to = clock.frame(tick+1-d.ticks);
    };
    if (ramp) update();
    for (int i = 0; i < frames; ++i) {
        double distance = fixed;
        if (ramp) {
            // Read the same fraction of a tick exactly d.ticks in the past.
            // Unlike current-BPM * note length this spans tempo changes.
            const int pos = first+i;
            if (tick < clock.endTick && pos >= end) { ++tick; update(); }
            if (tick < d.ticks || tick == clock.endTick) distance = 0;
            else {
                distance = std::lerp(double(start-from), double(end-to),
                                     (pos-start) / double(end-start));
            }
        }
        const Pair tapOut = tap(distance);
        const float left = data[2*i], right = data[2*i+1];
        // Ping-pong folds the send (not the dry path) to mono. First return
        // is on the left; only feedback swaps channels.
        Pair write = d.pingPong
            ? Pair{.5f * (left + right) + feed * tapOut.r, feed * tapOut.l}
            : Pair{left + feed * tapOut.l, right + feed * tapOut.r};
        if (std::abs(write.l) < 1e-24f) write.l = 0;
        if (std::abs(write.r) < 1e-24f) write.r = 0;
        line[cursor] = write;
        if (++cursor == int(line.size())) cursor = 0;
        valid = std::min(int(line.size()), valid+1);
        data[2*i] = dry * left + wet * tapOut.l;
        data[2*i+1] = dry * right + wet * tapOut.r;
    }
}
} // namespace ayaori::devices
