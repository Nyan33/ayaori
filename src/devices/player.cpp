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

Player::Player(const Plan& plan) {
    for (int t = 0; t <= Master; ++t) chain[t].prepare(plan.rack.bus[t], plan.rate);

    for (int t = 0; t < Master; ++t) {
        sampler[t].prepare(plan, t);
        kinu[t].prepare(plan,t);
        const auto& instrument=plan.rack.instruments[t];
        if(instrument.enabled&&instrument.kinu)
            instrumentFx[t].prepare(instrument.kinu->fx,plan.rate);
        dryTracks &= !plan.rack.instruments[t].enabled && !chain[t].audible() && !plan.vstWet[t];
    }
}

void Player::resetChains() noexcept {
    for (auto& ch : chain) ch.reset();
    for (auto& ch : instrumentFx) ch.reset();
}

void Player::reset() noexcept {
    resetChains();
    next = -1;
    levels = {};
}

void Player::continueFrom(Player& old, int position) noexcept {
    if (old.next != position) return;
    for (size_t i=0; i<chain.size(); ++i) chain[i].continueFrom(old.chain[i]);
    for(size_t i=0;i<instrumentFx.size();++i)instrumentFx[i].continueFrom(old.instrumentFx[i]);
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

void Player::process(const Plan& plan, int position, int frames, float* out,
                     std::array<float*,Master> taps) noexcept {
    for (int t = 0; t < Master; ++t) {
        if (!plan.usesVst[t] && plan.rack.instruments[t].enabled) {
            if(plan.rack.instruments[t].kinu){
                kinu[t].render(plan.gains[t],plan.controls[t],position,frames,scratch.data());
                // Instance processing belongs before pan, track inserts and Master.
                instrumentFx[t].process(plan.clock,position,frames,scratch.data());
            }
            else sampler[t].render(plan.gains[t], position, frames, scratch.data());
            if (plan.balance[t]!=50) {
                const float l=std::min(1.f,(100-plan.balance[t])/50.f);
                const float r=std::min(1.f,plan.balance[t]/50.f);
                for (int i=0;i<frames*2;i+=2) { scratch[i]*=l; scratch[i+1]*=r; }
            }
        } else renderTrack(plan, t, position, frames, scratch.data(), dryTracks ? out : nullptr);
        if(const auto& wet=plan.vstWet[t];wet && plan.vstMix[t]>0){
            const auto mix=plan.vstMix[t]*.01f;
            const auto ratio=double(wet->rate)/plan.rate;
            for(int i=0;i<frames;++i)for(int ch=0;ch<2;++ch)
                scratch[2*i+ch]=std::lerp(scratch[2*i+ch],wet->at((position+i)*ratio,ch),mix);
        }
        chain[t].process(plan.clock, position, frames, scratch.data(), levels.bus[t]);
        measure(levels.bus[t], scratch.data(), frames);
        if (taps[t]) std::copy_n(scratch.data(),2*frames,taps[t]);
        if (!dryTracks) {
            for (int i = 0; i < frames * 2; ++i) out[i] += scratch[i];
        }
    }
    chain[Master].process(plan.clock, position, frames, out, levels.bus[Master]);
    if (plan.master!=100) for(int i=0;i<frames*2;++i) out[i]*=plan.master*.01f;
    auto& meter = levels.bus[Master];
    measure(meter, out, frames);
}

void Player::render(const Plan& plan, int position, int frames, float* stereo, bool loop,
                    std::array<float*,Master> taps) noexcept {
    levels = {};
    if (frames <= 0) return;
    std::fill_n(stereo, size_t(frames) * 2, 0.f);
    for(auto tap:taps) if(tap) std::fill_n(tap,size_t(frames)*2,0.f);
    if (position < 0 || plan.frames <= 0) { reset(); return; }
    if (loop) position %= plan.frames;
    if (position != next) reset();
    while (frames > 0 && position < plan.frames) {
        const int n = std::min({frames, plan.frames - position, Block});
        process(plan, position, n, stereo, taps);
        for(auto& tap:taps) if(tap) tap+=n*2;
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
    if(source.tracks[track].external.binding)return; // No stale built-in preview.
    audio.resize(rate/5*2);
    if (source.rack == State{} && !source.tracks[track].sample.data && rate == Rate) {
        audition(track,pitch,velocity,0,int(audio.size()/2),audio.data());
        return;
    }
    Song preview;
    preview.rack = source.rack;
    auto& t = preview.tracks[track];
    t.gain = 100;
    t.sample=source.tracks[track].sample;
    t.balance=source.tracks[track].balance;
    preview.master=source.master;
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
