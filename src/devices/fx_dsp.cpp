// SPDX-License-Identifier: GPL-3.0-only
#include "fx_dsp.hpp"
#include <cmath>
#include <type_traits>

namespace ayaori::devices {

void FxChain::Unit::prepare(const Slot& slot, int rate) {
    id=slot.id;
    type=slot.type();
    enabled=slot.enabled();
    mix=slot.mix;
    const auto* info=describeFx(type);
    if (!info || info->latencyFrames!=0)
        throw std::invalid_argument("Effect needs a verified zero-latency path");
    if (!enabled) return;
    switch (type) {
    case Fx::Utility: dsp.emplace<Trim>().prepare(std::get<Utility>(slot.settings)); break;
    case Fx::Eq: dsp.emplace<Eq>().prepare(std::get<Equalizer>(slot.settings),rate); break;
    case Fx::Delay: dsp.emplace<Echo>().prepare(std::get<Delay>(slot.settings),rate); break;
    case Fx::Room: dsp.emplace<Room>().prepare(std::get<Reverb>(slot.settings),rate); break;
    case Fx::Dynamics: dsp.emplace<Comp>().prepare(std::get<Compressor>(slot.settings),rate); break;
    case Fx::Limiter: dsp.emplace<Guard>().prepare(std::get<Limiter>(slot.settings),rate); break;
    }
}
void FxChain::Unit::reset() noexcept {
    std::visit([](auto& fx) {
        if constexpr (requires { fx.reset(); }) fx.reset();
    },dsp);
}
void FxChain::Unit::continueFrom(Unit& old) noexcept {
    if (!enabled || !old.enabled || type!=old.type) return;
    std::visit([&](auto& fx) {
        using T=std::decay_t<decltype(fx)>;
        if constexpr (!std::is_same_v<T,Trim>)
            if (auto* prior=std::get_if<T>(&old.dsp)) fx.continueFrom(*prior);
    },dsp);
}
float FxChain::Unit::apply(const ClockMap& clock, int first, int frames, float* audio) noexcept {
    return std::visit([&](auto& fx) -> float {
        using T=std::decay_t<decltype(fx)>;
        if constexpr (std::is_same_v<T,Echo>) fx.process(clock,first,frames,audio);
        else if constexpr (std::is_same_v<T,Comp> || std::is_same_v<T,Guard>) return fx.process(audio,frames);
        else fx.process(audio,frames);
        return 0.f;
    },dsp);
}

void FxChain::prepare(const FxBus& bus, int rate) {
    if (!bus.valid() || rate<8000 || rate>192000)
        throw std::invalid_argument("Invalid effect chain or sample rate");
    hz=rate;
    hasMix=false;
    units.clear();
    units.reserve(bus.count);
    for (int i=0;i<bus.count;++i) {
        auto& current=units.emplace_back();
        current.prepare(bus.entries[i],rate);
        hasMix |= current.enabled && current.mix>0;
    }
}
void FxChain::reset() noexcept {
    for (auto& fx : units) fx.reset();
}
void FxChain::continueFrom(FxChain& old) noexcept {
    if (hz!=old.hz) return;
    // At most MaxFx² comparisons. ID, never row position, owns the tail.
    for (auto& fx : units) for (auto& prior : old.units) {
        if (fx.id!=prior.id) continue;
        fx.continueFrom(prior);
        break;
    }
}

void FxChain::process(const ClockMap& clock, int first, int frames,
                      float* audio, BusMeter& meter) noexcept {
    while (frames>0) {
        const int n=std::min(Block,frames);
        for (size_t j=0;j<units.size();++j) {
            auto& unit=units[j];
            auto& level=meter.effect[j];
            if (level.id!=unit.id) level={unit.id};
            if (unit.enabled) {
                if (unit.mix<100) std::copy_n(audio,2*n,dry.data());
                const float reduction=unit.apply(clock,first,n,audio);
                level.reductionDb=std::max(level.reductionDb,reduction);
                if (unit.type==Fx::Dynamics) meter.reductionDb=std::max(meter.reductionDb,reduction);
                if (unit.type==Fx::Limiter) meter.limitDb=std::max(meter.limitDb,reduction);
                // Zero Mix still clocks the processor. Power off skips its DSP,
                // resets the instance and feeds its input straight through.
                if (!unit.mix) std::copy_n(dry.data(),2*n,audio);
                else {
                    const float amount=unit.mix/100.f;
                    for (int i=0;i<2*n;++i) {
                        // Only an arithmetic guard against pathological stacks:
                        // +240 dBFS, not a hidden limiter at the master output.
                        const auto wet=std::isfinite(audio[i]) ? std::clamp(audio[i],-1.e12f,1.e12f) : 0.f;
                        audio[i]=unit.mix==100 ? wet : std::lerp(dry[i],wet,amount);
                    }
                }
            }
            for (int i=0;i<2*n;i+=2) {
                level.left=std::max(level.left,std::abs(audio[i]));
                level.right=std::max(level.right,std::abs(audio[i+1]));
            }
        }
        audio+=2*n;
        first+=n;
        frames-=n;
    }
}
} // namespace ayaori::devices
