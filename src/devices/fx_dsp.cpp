// SPDX-License-Identifier: GPL-3.0-only
#include "fx_dsp.hpp"
#include "native_fields.hpp"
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

void FxChain::Unit::prepare(Slot slot,int rate,const ControlBank& bank,
                            const ExternalEffectFactory& factory,int busId) {
    // Independent copies live in the prepared graph, never in the editor.
    // Power automation may enable a bypassed processor mid-block, so all
    // its memory must exist before publishing the plan to the device.
    int longestMs=0,longestTicks=0;
    bool timing=false;
    for(const auto& lane:bank){
        const auto& key=lane.key;
        if(key.device!=DeviceKind::Insert || key.instance!=slot.id || key.orphan)continue;
        const auto param=Native(key.parameter);
        const auto* field=nativeField(slot.type(),key.parameter);
        if(motion.size()>=32 || key.type!=int(slot.type()) ||
           (!field && param!=Native::Mix && param!=Native::Bypass))
            throw std::invalid_argument("Invalid insert controls");
        if(param==Native::Bypass){
            if(slot.type()==Fx::Neptunia)throw std::invalid_argument("Latency-changing automation");
            slot.power(true);
        }
        if(param==Native::Time || param==Native::Division || param==Native::Sync){
            timing=true;
            for(const auto& point:lane.values.keys){
                const int value=int(std::lround(lane.info.native(point.value)));
                if(param==Native::Time)longestMs=std::max(longestMs,value);
                if(param==Native::Division)longestTicks=std::max(longestTicks,value);
            }
        }
        motion.push_back({field,lane});
    }
    settings=slot.settings;
    id=slot.id;
    type=slot.type();
    enabled=slot.enabled();
    mix=slot.mix;
    const auto* info=describeFx(type);
    if (!info || (info->latencyFrames!=0 && type!=Fx::Neptunia))
        throw std::invalid_argument("Unverified effect latency");
    delay=enabled && type==Fx::Neptunia ? neptuniaLatency(rate) : 0;
    if (!enabled) return;
    if(type==Fx::Neptunia && !std::get<Neptunia>(slot.settings).binarySha.empty()){
        if(factory)external=factory(busId,slot,rate);
        if(!external){enabled=false;delay=0;return;}
        {
            if(external->latencyFrames()!=delay)
                throw std::invalid_argument("External Neptunia latency mismatch");
            externalDry.assign(size_t(2*delay),0.f);
            return;
        }
    }
    switch (type) {
    case Fx::Utility: dsp.emplace<Trim>().prepare(std::get<Utility>(slot.settings)); break;
    case Fx::Eq: dsp.emplace<Eq>().prepare(std::get<Equalizer>(slot.settings),rate); break;
    case Fx::Delay: {
        const auto& params=std::get<Delay>(slot.settings);
        auto& echo=dsp.emplace<Echo>();
        echo.prepare(params,rate);
        if(timing)echo.reserveTaps(std::max(params.ticks,longestTicks),std::max(params.ms,longestMs),rate);
        break;
    }
    case Fx::Room: dsp.emplace<Room>().prepare(std::get<Reverb>(slot.settings),rate,!motion.empty()); break;
    case Fx::Dynamics: dsp.emplace<Comp>().prepare(std::get<Compressor>(slot.settings),rate); break;
    case Fx::Limiter: dsp.emplace<Guard>().prepare(std::get<Limiter>(slot.settings),rate); break;
    case Fx::Neptunia: dsp.emplace<VoiceInsert>().prepare(std::get<Neptunia>(slot.settings),rate); break;
    }
}
void FxChain::Unit::reset() noexcept {
    if(external){
        externalCursor=0;externalPosition=0;
        std::fill(externalDry.begin(),externalDry.end(),0.f);
        external->reset();
        return;
    }
    std::visit([](auto& fx) {
        if constexpr (requires { fx.reset(); }) fx.reset();
    },dsp);
}
void FxChain::Unit::continueFrom(Unit& old) noexcept {
    if (!enabled || !old.enabled || type!=old.type) return;
    if(external || old.external){
        if(!external || !old.external || externalDry.size()!=old.externalDry.size())return;
        const auto& wanted=std::get<Neptunia>(settings);
        const auto& previous=std::get<Neptunia>(old.settings);
        if(wanted.binarySha!=previous.binarySha || wanted.port!=previous.port)return;
        // Transfer owned buffers/voice state without allocation or releasing
        // a native library in the callback. The retired graph gets our fresh
        // instance and is reclaimed by the existing control-thread collector.
        external.swap(old.external);
        externalDry.swap(old.externalDry);
        std::swap(externalCursor,old.externalCursor);
        std::swap(externalPosition,old.externalPosition);
        retune(0); // External parameters are independent of sample rate.
        return;
    }
    std::visit([&](auto& fx) {
        using T=std::decay_t<decltype(fx)>;
        if constexpr (!std::is_same_v<T,Trim>)
            if (auto* prior=std::get_if<T>(&old.dsp)) fx.continueFrom(*prior);
    },dsp);
}
float FxChain::Unit::apply(const ClockMap& clock,int first,int frames,float* audio,float* dry,
                           SlotMeter& display,const MidiBlock* midi,int upstream,int offset) noexcept {
    if(external){
        for(int i=0;i<2*frames;++i){
            dry[i]=externalDry[externalCursor];
            externalDry[externalCursor]=audio[i];
            if(++externalCursor==externalDry.size())externalCursor=0;
        }
        const int port=std::get<Neptunia>(settings).port;
        std::array<float,2*Block> wet{};
        const auto events=midi?midi->events(port,upstream):std::span<const MidiEvent>{};
        if(external->process(externalPosition,frames,audio,wet.data(),events,offset))
            std::copy_n(wet.data(),2*frames,audio);
        else std::copy_n(dry,2*frames,audio);
        externalPosition+=frames;
        return 0.f;
    }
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

void FxChain::Unit::retune(int rate) noexcept {
    if(external){
        const auto& p=std::get<Neptunia>(settings);
        const float values[]{p.transposeCents/100.f,p.formantCents/100.f,p.correction/100.f,
            float(p.speedMs),float(p.glideMs),float(p.chromatic),float(p.tonic),float(p.scale)};
        for(unsigned n=0;n<8;++n)external->parameter(8201+n,values[n]);
        return;
    }
    switch(type){
    case Fx::Utility: std::get<Trim>(dsp).prepare(std::get<Utility>(settings)); break;
    case Fx::Eq: std::get<Eq>(dsp).retune(std::get<Equalizer>(settings)); break;
    case Fx::Delay: std::get<Echo>(dsp).retune(std::get<Delay>(settings)); break;
    case Fx::Room: std::get<Room>(dsp).retune(std::get<Reverb>(settings),rate); break;
    case Fx::Dynamics: std::get<Comp>(dsp).retune(std::get<Compressor>(settings),rate); break;
    case Fx::Limiter: std::get<Guard>(dsp).retune(std::get<Limiter>(settings),rate); break;
    case Fx::Neptunia: std::get<VoiceInsert>(dsp).retune(std::get<Neptunia>(settings)); break;
    }
}
float FxChain::Unit::automate(const ClockMap& clock,int first,int count,float* audio,float* dry,
                              SlotMeter& display,const MidiBlock* midi,int upstream,int offset) noexcept {
    // At most seven four-control EQ bands plus Mix and Bypass. Segment
    // only on actual processor changes. A Mix ramp keeps one uninterrupted
    // pass through the effect and never drains or restarts its delay line.
    std::array<ControlCursor,32> cursors{};
    std::array<float,Block> amount{};
    for(size_t j=0;j<motion.size();++j)cursors[j]=ControlCursor(motion[j].lane.values,clock);
    float reduction=0;
    int start=0;
    auto render=[&](int end) noexcept {
        if(end<=start)return;
        if(!bypassed){
            auto* in=audio+2*start;
            if(!delay)std::copy_n(in,2*(end-start),dry);
            const auto peak=apply(clock,first+start,end-start,in,dry,display,midi,upstream,offset+start);
            reduction=std::max(reduction,peak);
            for(int i=start;i<end;++i){
                for(int ch=0;ch<2;++ch){
                    const int pos=2*i+ch;
                    const float wet=std::isfinite(audio[pos])?std::clamp(audio[pos],-1.e12f,1.e12f):0.f;
                    const float original=dry[pos-2*start];
                    audio[pos]=amount[i]<=0.f?original:amount[i]>=1.f?wet:std::lerp(original,wet,amount[i]);
                }
            }
        }
        start=end;
    };
    for(int i=0;i<count;++i){
        amount[i]=mix/100.f;
        const auto time=[&](int lag){
            return midi?midi->position(lag,offset+i):std::max(0,first+i-lag);
        };
        bool change=false,nextBypass=bypassed;
        for(size_t j=0;j<motion.size();++j){
            const auto& m=motion[j];
            const auto which=Native(m.lane.key.parameter);
            const int pos=time(upstream+(which==Native::Mix?delay:0));
            const auto code=cursors[j].at(pos);
            if(which==Native::Mix)amount[i]=float(code/ControlScale);
            else if(which==Native::Bypass)nextBypass=code>=ControlScale/2;
            else{
                const auto& field=*m.field;
                const auto native=m.lane.info.native(code);
                const int next=std::clamp(int(std::lround(native*field.divisor)),field.minimum,field.maximum);
                if(next!=field.read(settings)){
                    field.write(settings,next);
                    change=true;
                }
            }
        }
        if(change || nextBypass!=bypassed){
            render(i);
            if(change)retune(clock.rate);
            if(nextBypass && !bypassed)reset();
            bypassed=nextBypass;
        }
    }
    render(count);
    return reduction;
}

void FxChain::prepare(const FxBus& bus,int rate,const ControlBank& bank,
                      const ExternalEffectFactory& factory,int busId) {
    if (!bus.valid() || rate<8000 || rate>192000)
        throw std::invalid_argument("Invalid effect chain or sample rate");
    hz=rate;
    latency=0;
    hasMix=false;
    units.clear();
    units.reserve(bus.count);
    for (int i=0;i<bus.count;++i) {
        auto& current=units.emplace_back();
        current.prepare(bus.entries[i],rate,bank,factory,busId);
        latency+=current.delay;
        hasMix |= current.enabled && (current.mix>0 || current.delay>0 || !current.motion.empty());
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
            if(unit.enabled && !unit.motion.empty()){
                const float reduction=unit.automate(clock,first,n,audio,dry.data(),level,midi,upstream,offset);
                upstream+=unit.delay;
                level.reductionDb=std::max(level.reductionDb,reduction);
                if(unit.type==Fx::Dynamics)meter.reductionDb=std::max(meter.reductionDb,reduction);
                if(unit.type==Fx::Limiter)meter.limitDb=std::max(meter.limitDb,reduction);
            }else if (unit.enabled) {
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
