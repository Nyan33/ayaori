// SPDX-License-Identifier: GPL-3.0-only
#include "fx_dsp.hpp"
#include <cmath>
#include <type_traits>

namespace ayaori::devices {

static_assert(neptuniaLatency(48000)==::neptunia::Engine::latencyFor(48000));
static_assert(neptuniaLatency(44100)==::neptunia::Engine::latencyFor(44100));
static_assert(Block==MidiBlockFrames);
void VoiceInsert::prepare(const Neptunia& settings,int rate) {
    if(!engine.prepare(rate) || engine.latencyFrames()!=unsigned(neptuniaLatency(rate)))
        throw std::runtime_error("Neptunia cannot prepare this audio format.");
    engine.setParameters(voiceParameters(settings));
    line.assign(2*engine.latencyFrames(),0.f);
    cursor=0;
    port=settings.port;
}
void VoiceInsert::reset() noexcept {
    cursor=0;
    std::fill(line.begin(),line.end(),0.f);
    engine.reset();
}
void VoiceInsert::continueFrom(VoiceInsert& previous) noexcept {
    if(line.size()!=previous.line.size())return;
    const auto settings=engine.parameters();
    engine.swap(previous.engine);
    engine.setParameters(settings);
    if(port!=previous.port)engine.panic();
    std::swap(cursor,previous.cursor);
    line.swap(previous.line);
}
void VoiceInsert::process(float* audio,int count,float* dry,::neptunia::Telemetry& display,
                          const MidiBlock* midi,int upstream,int offset) noexcept {
    for(int i=0;i<2*count;++i){
        dry[i]=line[cursor];
        line[cursor]=audio[i];
        if(++cursor==line.size())cursor=0;
    }
    // Never use future notes, even for an effect later in the same chain.
    // Split exactly at note events, not at device-block boundaries.
    std::array<float,2*Block> wet;
    int at=0;
    auto runUntil=[&](int end) noexcept {
        if(end<=at)return;
        engine.process(audio+2*at,wet.data()+2*at,unsigned(end-at));
        at=end;
    };
    if(midi)for(const auto& e:midi->events(port,upstream)){
        if(e.offset<offset)continue;
        if(e.offset>=offset+count)break;
        runUntil(e.offset-offset);
        switch(e.kind){
        case MidiKind::Panic: engine.panic(); break;
        case MidiKind::NoteOff: engine.noteOff(e.id,e.track); break;
        case MidiKind::NoteOn: engine.noteOn(e.id,float(e.pitch),e.track); break;
        }
    }
    runUntil(count);
    std::copy_n(wet.data(),2*count,audio);
    display=engine.telemetry();
}

void FxChain::Unit::prepare(const Slot& slot, int rate) {
    id=slot.id;
    type=slot.type();
    enabled=slot.enabled();
    mix=slot.mix;
    const auto* info=describeFx(type);
    if (!info || (info->latencyFrames!=0 && type!=Fx::Neptunia))
        throw std::invalid_argument("Unverified effect latency");
    delay=enabled && type==Fx::Neptunia ? neptuniaLatency(rate) : 0;
    if (!enabled) return;
    switch (type) {
    case Fx::Utility: dsp.emplace<Trim>().prepare(std::get<Utility>(slot.settings)); break;
    case Fx::Eq: dsp.emplace<Eq>().prepare(std::get<Equalizer>(slot.settings),rate); break;
    case Fx::Delay: dsp.emplace<Echo>().prepare(std::get<Delay>(slot.settings),rate); break;
    case Fx::Room: dsp.emplace<Room>().prepare(std::get<Reverb>(slot.settings),rate); break;
    case Fx::Dynamics: dsp.emplace<Comp>().prepare(std::get<Compressor>(slot.settings),rate); break;
    case Fx::Limiter: dsp.emplace<Guard>().prepare(std::get<Limiter>(slot.settings),rate); break;
    case Fx::Neptunia: dsp.emplace<VoiceInsert>().prepare(std::get<Neptunia>(slot.settings),rate); break;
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
float FxChain::Unit::apply(const ClockMap& clock,int first,int frames,float* audio,float* dry,
                           SlotMeter& display,const MidiBlock* midi,int upstream,int offset) noexcept {
    return std::visit([&](auto& fx) -> float {
        using T=std::decay_t<decltype(fx)>;
        if constexpr (std::is_same_v<T,VoiceInsert>)
            fx.process(audio,frames,dry,display.voice,midi,upstream,offset);
        else if constexpr (std::is_same_v<T,Echo>){
            if(!upstream || !midi)fx.process(clock,std::max(0,first-upstream),frames,audio);
            else for(int at=0;at<frames;){
                const int start=midi->position(upstream,offset+at);
                const int n=std::clamp(midi->contiguous(upstream,offset+at),1,frames-at);
                fx.process(clock,std::max(0,start),n,audio+2*at);
                at+=n;
            }
        }
        else if constexpr (std::is_same_v<T,Comp> || std::is_same_v<T,Guard>) return fx.process(audio,frames);
        else fx.process(audio,frames);
        return 0.f;
    },dsp);
}

void FxChain::prepare(const FxBus& bus, int rate) {
    if (!bus.valid() || rate<8000 || rate>192000)
        throw std::invalid_argument("Invalid effect chain or sample rate");
    hz=rate;
    latency=0;
    hasMix=false;
    units.clear();
    units.reserve(bus.count);
    for (int i=0;i<bus.count;++i) {
        auto& current=units.emplace_back();
        current.prepare(bus.entries[i],rate);
        latency+=current.delay;
        hasMix |= current.enabled && (current.mix>0 || current.delay>0);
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
                      float* audio, BusMeter& meter,const MidiBlock* midi,int upstreamDelayFrames) noexcept {
    int offset=0;
    while (frames>0) {
        int upstream=upstreamDelayFrames;
        const int n=std::min(Block,frames);
        for (size_t j=0;j<units.size();++j) {
            auto& unit=units[j];
            auto& level=meter.effect[j];
            if (level.id!=unit.id) level={unit.id};
            if (unit.enabled) {
                if (unit.mix<100 && !unit.delay) std::copy_n(audio,2*n,dry.data());
                const float reduction=unit.apply(clock,first,n,audio,dry.data(),level,midi,upstream,offset);
                upstream+=unit.delay;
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
        offset+=n;
        first+=n;
        frames-=n;
    }
}
} // namespace ayaori::devices
