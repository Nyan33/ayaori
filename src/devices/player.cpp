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
    trim.prepare(bus.utility);
    eq.prepare(bus.equalizer, plan.rate);
    echo.prepare(bus.delay, plan.rate);
    room.prepare(bus.reverb, plan.rate);
    comp.prepare(bus.compressor, plan.rate);
}

void Player::Chain::reset() noexcept {
    eq.reset();
    echo.reset();
    room.reset();
    comp.reset();
}

bool Player::Chain::active() const noexcept {
    return trim.active() || eq.active() || echo.active() || room.active() || comp.active();
}

void Player::Chain::process(const ClockMap& clock, float* data, int frames, int position,
                            Meters::Bus& meter) noexcept {
    trim.process(data, frames);
    eq.process(data, frames);
    echo.process(clock, position, frames, data);
    room.process(data, frames);
    meter.reductionDb = std::max(meter.reductionDb, comp.process(data, frames));
}

Player::Player(const Plan& plan) {
    guard.prepare(plan.rack.limiter, plan.rate);
    for (int t = 0; t <= Master; ++t) chain[t].prepare(plan.rack.bus[t], plan);

    for (int t = 0; t < Master; ++t) {
        sampler[t].prepare(plan, t);
        dryTracks &= !plan.rack.instruments[t].enabled && !chain[t].active();
    }
}

void Player::resetChains() noexcept {
    guard.reset();
    for (auto& ch : chain) ch.reset();
}

void Player::reset() noexcept {
    resetChains();
    next = -1;
    levels = {};
}

void Player::continueFrom(Player& old, int position) noexcept {
    if (old.next != position) return;
    for (size_t i=0; i<chain.size(); ++i) {
        auto& nextBus = chain[i];
        auto& prior = old.chain[i];
        nextBus.eq.continueFrom(prior.eq);
        nextBus.echo.continueFrom(prior.echo);
        nextBus.room.continueFrom(prior.room);
        nextBus.comp.continueFrom(prior.comp);
    }
    guard.continueFrom(old.guard);
    next = position;
}

int Stream::continueFrom(Stream& old, int position) noexcept {
    const auto& before = old.plan.clock;
    const auto& after = plan.clock;
    const int tick = std::clamp(before.tick(position),0,SongTicks-1);
    const int start = before.frame(tick);
    const double part = (position-start)/double(std::max(1,before.frame(tick+1)-start));
    const int mapped = std::clamp(int(std::lround(std::lerp(double(after.frame(tick)),
                                                          double(after.frame(tick+1)),part))),
                                  0,plan.frames-1);
    if (mapped == position && plan.rate == old.plan.rate)
        player.continueFrom(old.player,position);
    return mapped;
}

void Player::process(const Plan& plan, int position, int frames, float* out) noexcept {
    for (int t = 0; t < Master; ++t) {
        if (plan.rack.instruments[t].enabled)
            sampler[t].render(plan.gains[t], position, frames, scratch.data());
        else renderTrack(plan, t, position, frames, scratch.data(), dryTracks ? out : nullptr);
        chain[t].process(plan.clock, scratch.data(), frames, position, levels.bus[t]);
        measure(levels.bus[t], scratch.data(), frames);
        if (!dryTracks) {
            for (int i = 0; i < frames * 2; ++i) out[i] += scratch[i];
        }
    }
    chain[Master].process(plan.clock, out, frames, position, levels.bus[Master]);
    auto& meter = levels.bus[Master];
    meter.limitDb = std::max(meter.limitDb, guard.process(out, frames));
    measure(meter, out, frames);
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

Cue::Cue(const Song& source, int track, int pitch, int velocity, int rate) {
    if (track < 0 || track >= Master || pitch < 24 || pitch > 95 || velocity <= 0 ||
        rate < 8000 || rate > 192000) return;
    audio.resize(rate/5*2);
    if (source.rack == State{} && rate == Rate) {
        audition(track,pitch,velocity,0,int(audio.size()/2),audio.data());
        return;
    }
    Song preview;
    preview.rack = source.rack;
    auto& t = preview.tracks[track];
    t.gain = 100;
    t.clips[0].notes.push_back({preview.nextId++,0,Step,pitch,std::min(velocity,127)});
    Stream stream(preview, rate);
    stream.render(0,int(audio.size()/2),audio.data());
    const int fade = std::min(int(audio.size()/2),rate/200);
    for (int i = 0; i < fade*2; ++i) audio[audio.size()-1-i] *= float(i/2)/fade;
}

void Cue::add(int age, int frames, float* stereo) const noexcept {
    if (age < 0) return;
    const int n = std::min(frames, int(audio.size()/2)-age);
    for (int i = 0; i < 2*n; ++i) stereo[i] += audio[2*age+i];
}

} // namespace ayaori::devices
