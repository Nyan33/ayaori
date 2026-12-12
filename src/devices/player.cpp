// SPDX-License-Identifier: GPL-3.0-only
#include "player.hpp"
#include <algorithm>
#include <cmath>

namespace ayaori::devices {

static void measure(Meters::Bus& bus, const float* audio, int frames) noexcept {
    for (int i = 0; i < frames * 2; i += 2) {
        bus.left = std::max(bus.left, std::abs(audio[i]));
        bus.right = std::max(bus.right, std::abs(audio[i + 1]));
    }
}

void Player::Chain::prepare(const Bus& bus, const Plan& plan) {
    eq.prepare(bus.equalizer, plan.rate);
    echo.prepare(bus.delay, plan.rate);
}

void Player::Chain::reset() noexcept {
    eq.reset();
    echo.reset();
}

bool Player::Chain::active() const noexcept {
    return eq.active() || echo.active();
}

void Player::Chain::process(const ClockMap& clock, float* data, int frames, int position) noexcept {
    eq.process(data, frames);
    echo.process(clock, position, frames, data);
}

Player::Player(const Plan& plan) {
    for (int t = 0; t <= Master; ++t) chain[t].prepare(plan.rack.bus[t], plan);

    for (int t = 0; t < Master; ++t) {
        sampler[t].prepare(plan, t);
        dryTracks &= !plan.rack.instruments[t].enabled && !chain[t].active();
    }
}

void Player::resetChains() noexcept {
    for (auto& ch : chain) ch.reset();
}

void Player::reset() noexcept {
    resetChains();
    next = -1;
    levels = {};
}

void Player::process(const Plan& plan, int position, int frames, float* out) noexcept {
    for (int t = 0; t < Master; ++t) {
        if (plan.rack.instruments[t].enabled)
            sampler[t].render(plan.gains[t], position, frames, scratch.data());
        else renderTrack(plan, t, position, frames, scratch.data());
        chain[t].process(plan.clock, scratch.data(), frames, position);
        measure(levels.bus[t], scratch.data(), frames);
        if (!dryTracks) {
            for (int i = 0; i < frames * 2; ++i) out[i] += scratch[i];
        }
    }
    if (dryTracks) ayaori::render(plan, position, frames, out);
    chain[Master].process(plan.clock, out, frames, position);
    measure(levels.bus[Master], out, frames);
}

void Player::render(const Plan& plan, int position, int frames, float* stereo, bool loop) noexcept {
    levels = {};
    if (frames <= 0) return;
    std::fill_n(stereo, size_t(frames) * 2, 0.f);
    if (position < 0 || plan.frames <= 0) { reset(); return; }
    if (loop) position %= plan.frames;
    if (position != next) reset();
    while (frames > 0 && position < plan.frames) {
        const int n = std::min({frames, plan.frames - position, Block});
        process(plan, position, n, stereo);
        stereo += 2 * n;
        frames -= n;
        position += n;
        if (position == plan.frames && loop) {
            position = 0;
            resetChains();
        }
    }
    next = position;
}

} // namespace ayaori::devices
