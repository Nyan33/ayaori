// SPDX-License-Identifier: GPL-3.0-only
#include "player.hpp"
#include "strip_motion.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace ayaori::devices {

MidiBlock::MidiBlock(const Plan& plan) {
    // At 8 kHz and 200 BPM one Step is still 600 frames, more than one
    // quantum. A block can cross one loop boundary, hence two independent
    // windows and at most two chases of 12 voices on each of the 16 tracks.
    static_assert(8000*60/200/4 > MidiBlockFrames);
    scratch.resize(2*(plan.midi.peak+12*MaxTracks+1));
}

void MidiBlock::begin(const Plan& plan,int position,int frames,bool loop,
                      int previousFrames,bool resync) noexcept {
    source=&plan;
    first=position;
    count=std::clamp(frames,0,MidiBlockFrames);
    history=std::max(previousFrames,0);
    looping=loop;
    chase=resync;
}

int MidiBlock::position(int upstream,int offset) const noexcept {
    if(!source || upstream<0 || offset<0 || offset>=count)return 0;
    const auto range=source->range(looping);
    int64_t frame=int64_t(first)+offset-upstream;
    if(!looping)return int(std::clamp<int64_t>(frame,0,std::numeric_limits<int>::max()));
    const auto period=range.end-range.first;
    if(period<=0)return range.first;
    frame=(frame-range.first)%period;
    return range.first+int(frame<0?frame+period:frame);
}

int MidiBlock::contiguous(int upstream,int offset) const noexcept {
    if(!source || upstream<0 || offset<0 || offset>=count)return 0;
    const int left=count-offset;
    if(!looping)return left;
    return std::min(left,source->range(true).end-position(upstream,offset));
}

std::span<const MidiEvent> MidiBlock::events(int port,int upstream) const noexcept {
    if(!source || !count || port<1 || port>MaxMidiPort || upstream<0)return {};
    const auto score=source->midi.steps();
    const auto range=source->range(looping);
    const int skip=std::clamp(upstream-history,0,count);
    std::size_t used=0;
    auto put=[&](MidiEvent message,int offset) {
        if(used<scratch.size()) {
            message.offset=offset;
            scratch[used]=message;
        }
        ++used;
    };
    // Empty pipeline history is not the previous pass. In particular a
    // delayed insert must not chase a future loop note during start-up.
    if(skip && chase)put({MidiKind::Panic,0,port},0);
    for(int offset=skip;offset<count;) {
        const int frame=position(upstream,offset);
        const int n=contiguous(upstream,offset);
        if(n<=0)break;
        if(!looping && frame>=range.end) {
            if(frame==range.end || chase)put({MidiKind::Panic,0,port},offset);
            break;
        }
        const bool sync=(offset==0 && chase) || int64_t(history)+offset==upstream ||
                        (looping && frame==range.first);
        auto it=std::lower_bound(score.begin(),score.end(),frame,
            [](const auto& step,int f){return step.message.offset<f;});
        if(sync) {
            // Chase in attack order so the most recent held note wins.
            // Panic also reaches a just-disconnected port, never a stuck key.
            put({MidiKind::Panic,0,port},offset);
            auto firstHeld=std::upper_bound(score.begin(),it,frame,
                [](int f,const auto& step){return f<step.through;});
            for(auto prev=firstHeld;prev!=it;++prev)
                if(prev->end>frame && prev->message.port==port)put(prev->message,offset);
        }
        for(;it!=score.end() && it->message.offset<frame+n;++it) {
            const auto& e=it->message;
            if(e.port==port && !(sync && e.offset==frame && e.kind==MidiKind::NoteOff))
                put(e,offset+e.offset-frame);
        }
        offset+=n;
    }
    // A caller handing this block a different unprepared Plan must never
    // trigger a callback allocation or leave a partial chord held.
    if(used>scratch.size()) {
        scratch[0]={MidiKind::Panic,0,port};
        used=1;
    }
    return {scratch.data(),used};
}

static void measure(Meters::Bus& bus, const float* audio, int frames) noexcept {
    for (int i = 0; i < frames * 2; i += 2) {
        bus.left = std::max(bus.left, std::abs(audio[i]));
        bus.right = std::max(bus.right, std::abs(audio[i + 1]));
    }
}

void Player::Alignment::route(const float* audio,int frames,float* tap,Meters::Bus& level,
                              const Destinations& outputs) noexcept {
    const auto size=line.size();
    if(!size) {
        measure(level,audio,frames);
        if(tap)std::copy_n(audio,2*frames,tap);
        for(int s=0;s<count;++s) {
            auto* mix=outputs[sends[s].index];
            for(int i=0;i<frames*2;++i)mix[i]+=audio[i];
        }
        return;
    }
    for(int i=0;i<frames*2;++i) {
        const float input=audio[i];
        const float heard=available<size?0.f:line[cursor];
        for(int s=0;s<count;++s) {
            const auto [index,lag]=sends[s];
            const auto read=cursor>=lag ? cursor-lag : cursor+size-lag;
            outputs[index][i]+=!lag ? input : available<lag ? 0.f : line[read];
        }
        if(tap)tap[i]=heard;
        auto& peak=i%2?level.right:level.left;
        peak=std::max(peak,std::abs(heard));
        line[cursor]=input;
        if(++cursor==size)cursor=0;
        if(available<size)++available;
    }
}

Player::Player(const Plan& plan,bool inputOnly):gates(plan.midi),rate(plan.rate) {
    const auto& graph=plan.rack.routing;
    groupCount=graph.order(order);
    if(groupCount<0)throw std::invalid_argument("Invalid mixer routing");
    if(groupCount)sums.resize(MaxBuses);
    topology=graph.outputs;
    dryTracks=!inputOnly && !plan.rack.hasRouting();
    auto source=[&](int t) {
        return t<Master ? plan.active[t] && (!inputOnly || plan.usesVst[t] || plan.usesAy[t]) && !plan.rack.instruments[t].midiPort : graph.exists(t);
    };
    for(int t=0;t<BusCount;++t) {
        if(!source(t))continue;
        const auto& bus=plan.rack.bus[t];
        chain[t].prepare(bus,plan.rate,plan.motion[t],plan.externalEffects,t);
        for(int i=0;i<bus.count;++i) {
            const auto& slot=bus.entries[i];
            if(slot.enabled() && slot.type()==Fx::Neptunia) {
                delayedSlots.emplace_back(t,slot.id);
                receivers.push_back(std::get<Neptunia>(slot.settings).port);
            }
        }
    }
    // Topological traversal happens once on the preparation thread. Keep
    // disconnected sources on the same timeline for isolated stem export.
    auto propagate=[&](int t) {
        const int end=upstream[t]+chain[t].latencyFrames();
        trackLag=std::max(trackLag,end);
        for(int dest=Master;dest<BusCount;++dest)
            if(graph.feeds(t,dest))upstream[dest]=std::max(upstream[dest],end);
    };
    for(int t=0;t<Master;++t)if(source(t))propagate(t);
    for(int i=0;i<groupCount;++i)propagate(order[i]);
    upstream[Master]=trackLag;
    latency=trackLag+chain[Master].latencyFrames();
    if(latency) {
        if(!inputOnly)midi.emplace(plan);
        dryTracks=false;
    }
    for(int t=0;t<Master;++t) {
        if(!source(t))continue;
        if(inputOnly)continue;
        sampler[t].prepare(plan,t);
        kinu[t].prepare(plan,t);
        const auto& instrument=plan.rack.instruments[t];
        if(instrument.enabled&&instrument.kinu)
            instrumentFx[t].prepare(instrument.kinu->fx,plan.rate);
        dryTracks &= !instrument.enabled && !chain[t].audible() && !plan.vstWet[t];
    }
    // When the legacy dry fast path is available renderTrack() already
    // sums into the output in original note order (bit-identical old songs).
    if(!dryTracks)for(int t=0;t<BusCount;++t) {
        if(t==Master || !source(t))continue;
        auto& timing=alignment[t];
        const int end=upstream[t]+chain[t].latencyFrames();
        timing.line.resize(2*(latency-end));
        for(int dest=Master;dest<BusCount;++dest)if(graph.feeds(t,dest))
            timing.sends[timing.count++]={dest-Master,std::size_t(2*(upstream[dest]-end))};
    }
}

void Player::resetChains() noexcept {
    for (auto& ch : chain) ch.reset();
    for (auto& ch : instrumentFx) ch.reset();
    for(auto& delay:alignment)delay.cursor=delay.available=0;
}

void Player::reset() noexcept {
    resetChains();
    next = -1;
    levels = {};
}

// Do not reset a legato glide for a rename, unrelated edit or a change
// to future notes. Compare only the ordered chord immediately BEFORE the
// next source frame of each delayed stage; an off exactly there is pending.
// For a pathological stack of rapid mutes, fall back to a safe fresh chase
// rather than compare arbitrarily much of the score in a callback.
static bool sameHeld(std::span<const MidiSchedule::Stamp> a,
                     std::span<const MidiSchedule::Stamp> b,int frame) noexcept {
    auto candidates=[frame](std::span<const MidiSchedule::Stamp> score) {
        const auto end=std::lower_bound(score.begin(),score.end(),frame,
            [](const auto& step,int f){return step.message.offset<f;});
        const auto start=std::lower_bound(score.begin(),end,frame,
            [](const auto& step,int f){return step.through<f;});
        return std::span(start,end);
    };
    a=candidates(a);
    b=candidates(b);
    if(a.size()+b.size()>4096)return false;
    auto held=[frame](std::span<const MidiSchedule::Stamp>& data)->const MidiEvent* {
        while(!data.empty()) {
            const auto& step=data.front();
            data=data.subspan(1);
            if(step.message.kind==MidiKind::NoteOn && step.end>=frame)return &step.message;
        }
        return nullptr;
    };
    for(;;) {
        auto* left=held(a);
        auto* right=held(b);
        if(!left || !right)return left==right;
        if(*left!=*right)return false;
    }
}

void Player::continueFrom(Player& old, int position) noexcept {
    // Never inherit a partially primed line from a different latency
    // topology. A control-only edit keeps both dry and wet history intact.
    if(old.next!=position || old.rate!=rate || old.delayedSlots!=delayedSlots ||
       topology!=old.topology || upstream!=old.upstream)return;
    for(int i=0;i<BusCount;++i)
        if(alignment[i].line.size()!=old.alignment[i].line.size())return;
    for(int i=0;i<BusCount;++i) {
        auto& here=alignment[i];
        auto& there=old.alignment[i];
        here.line.swap(there.line);
        here.cursor=there.cursor;
        here.available=there.available;
    }
    input=old.input;
    history=old.history;
    bounds=old.bounds;
    looping=old.looping;
    chase=old.chase || receivers!=old.receivers;
    for(int delay=0;!chase && delay<latency && delay<=history;delay+=neptuniaLatency(rate)) {
        int frame=input-delay;
        if(looping && frame<bounds.first) {
            const int span=bounds.end-bounds.first;
            frame=bounds.end-1-(bounds.first-1-frame)%span;
        }
        chase=!sameHeld(gates.steps(),old.gates.steps(),frame);
    }
    for (size_t i=0; i<chain.size(); ++i) chain[i].continueFrom(old.chain[i]);
    for(size_t i=0;i<instrumentFx.size();++i)instrumentFx[i].continueFrom(old.instrumentFx[i]);
    next = position;
}

int Stream::continueFrom(Stream& old, int position) noexcept {
    const auto& before = old.plan.clock;
    const auto& after = plan.clock;
    const int tick = std::clamp(before.tick(position),0,before.endTick-1);
    const int start = before.frame(tick);
    const double part = (position-start)/double(std::max(1,before.frame(tick+1)-start));
    const int mapped = std::clamp(int(std::lround(std::lerp(double(after.frame(tick)),
                                                          double(after.frame(tick+1)),part))),
                                  0,after.frame(after.endTick)-1);
    if (mapped == position && plan.rate == old.plan.rate)
        player.continueFrom(old.player,position);
    return mapped;
}

Player::Destinations Player::clearSums(float* out,int frames) noexcept {
    Destinations outputs{out};
    for(int i=0;i<groupCount;++i) {
        const int index=order[i]-FirstBus;
        outputs[index+1]=sums[index].data();
        std::fill_n(outputs[index+1],2*frames,0.f);
    }
    return outputs;
}

void Player::finishMix(const Plan& plan,int position,int frames,const Destinations& outputs,
                       const MidiBlock* messages,std::array<float*,MaxBuses> busTaps) noexcept {
    auto* out=outputs[0];
    for(int i=0;i<groupCount;++i) {
        const int t=order[i];
        auto* audio=outputs[t-Master];
        chain[t].process(plan.clock,position,frames,audio,levels.bus[t],messages,upstream[t]);
        finishStrip(plan,t,position,frames,audio,messages,upstream[t]+chain[t].latencyFrames());
        alignment[t].route(audio,frames,busTaps[t-FirstBus],levels.bus[t],outputs);
    }
    chain[Master].process(plan.clock,position,frames,out,levels.bus[Master],messages,trackLag);
    finishStrip(plan,Master,position,frames,out,messages,latency);
    auto& meter = levels.bus[Master];
    measure(meter, out, frames);
}

void Player::monitor(const Plan& plan,int t,int position,const float* audio,int frames,
                     float* stereo,unsigned session) noexcept {
    if(t<0 || t>=Master || (!plan.usesVst[t] && !plan.usesAy[t]) || !session)return;
    if(monitorSession!=session) {
        if(monitorSession)resetChains();
        monitorSession=session;
    }
    levels={};
    position=std::clamp(position,0,plan.frames-1);
    while(frames>0) {
        const int n=std::min(frames,Block);
        std::fill_n(warm.data(),2*n,0.f);
        const auto outputs=clearSums(warm.data(),n);
        std::copy_n(audio,2*n,scratch.data());
        chain[t].process(plan.clock,position,n,scratch.data(),levels.bus[t]);
        alignment[t].route(scratch.data(),n,nullptr,levels.bus[t],outputs);
        finishMix(plan,position,n,outputs,nullptr,{});
        for(int i=0;i<2*n;++i)stereo[i]+=warm[i];
        audio+=2*n;stereo+=2*n;frames-=n;
    }
}

void Player::process(const Plan& plan, int position, int frames, float* out,
                     std::array<float*,Master> taps,std::array<float*,MaxBuses> busTaps) noexcept {
    const auto outputs=clearSums(out,frames);
    if(midi)midi->begin(plan,position,frames,looping,history,chase);
    const auto* messages=midi?&*midi:nullptr;
    const bool drain=!looping && position>=bounds.end;
    for (int t = 0; t < Master; ++t) {
        if (!plan.active[t] || plan.rack.instruments[t].midiPort) continue;
        if(drain)std::fill_n(scratch.data(),2*frames,0.f);
        else if (!plan.usesVst[t] && !plan.usesAy[t] && plan.rack.instruments[t].enabled) {
            if(plan.rack.instruments[t].kinu){
                kinu[t].render(plan.gains[t],plan.controls[t],plan.clock,position,frames,scratch.data());
                // Instance processing belongs before pan, track inserts and Master.
                instrumentFx[t].process(plan.clock,position,frames,scratch.data());
            }
            else sampler[t].render(plan.gains[t], plan.clock, position, frames, scratch.data());
            PanCursor pan(plan,t,plan.balance[t]);
            ControlCursor level;
            for(const auto& lane:plan.motion[t])if(lane.key.device==DeviceKind::SoundFont)
                level=ControlCursor(lane.values,plan.clock);
            if(pan.curve || plan.balance[t]!=50 || level){
                const auto initial=plan.rack.instruments[t].levelDb10/10.;
                for(int i=0;i<frames;++i){
                    pan.advance(position+i);
                    const auto amplitude=level?float(std::pow(10.,(66.*level.at(position+i)/ControlScale-60.-initial)/20.)):1.f;
                    scratch[2*i]*=pan.left*amplitude;
                    scratch[2*i+1]*=pan.right*amplitude;
                }
            }
        } else renderTrack(plan, t, position, frames, scratch.data(), dryTracks ? out : nullptr);
        if(const auto& wet=plan.vstWet[t];!drain && wet && plan.vstMix[t]>0){
            const auto mix=plan.vstMix[t]*.01f;
            const auto ratio=double(wet->rate)/plan.rate;
            for(int i=0;i<frames;++i)for(int ch=0;ch<2;++ch)
                scratch[2*i+ch]=std::lerp(scratch[2*i+ch],wet->at((position+i)*ratio,ch),mix);
        }
        chain[t].process(plan.clock,position,frames,scratch.data(),levels.bus[t],messages);
        alignment[t].route(scratch.data(),frames,taps[t],levels.bus[t],outputs);
    }
    finishMix(plan,position,frames,outputs,messages,busTaps);
    history=std::min(history+frames,latency+1);
    chase=false;
    input+=frames;
    if(looping && input==bounds.end) {
        input=bounds.first;
        // The delayed samples are already in flight. Feed the next pass
        // continuously, with a timed panic/chase in each insert, not a
        // second gap of startup silence. Keep legacy zero-latency loops.
        if(!latency)resetChains();
    }
}

int Player::quantum(int remaining) const noexcept {
    const int limit=std::min(remaining,Block);
    return input<bounds.end ? std::min(limit,bounds.end-input) : limit;
}

int Player::prime(const Plan& plan,int position,int budget,bool loop) noexcept {
    if(position<0 || plan.frames<=0)return 0;
    const auto range=plan.range(loop);
    if(loop)position=range.wrap(position);
    if(position>=range.end)return 0;
    const bool movedBoundary=range.end!=bounds.end && (loop || input>std::min(range.end,bounds.end));
    if(position!=next || (latency && (loop!=looping || range.first!=bounds.first || movedBoundary))) {
        if(next>=0)resetChains();
        next=input=position;
        history=0;
        chase=true;
    }
    looping=loop;
    bounds=range;
    const int total=std::max(0,std::min(budget,latency-history));
    for(int left=total;left>0;) {
        const int n=quantum(left);
        std::fill_n(warm.data(),2*n,0.f);
        process(plan,input,n,warm.data(),{},{});
        left-=n;
    }
    return total;
}

void Player::render(const Plan& plan, int position, int frames, float* stereo, bool loop,
                    std::array<float*,Master> taps,std::array<float*,MaxBuses> busTaps) noexcept {
    levels = {};
    if (frames <= 0) return;
    std::fill_n(stereo, size_t(frames) * 2, 0.f);
    for(auto tap:taps) if(tap) std::fill_n(tap,size_t(frames)*2,0.f);
    for(auto tap:busTaps) if(tap) std::fill_n(tap,size_t(frames)*2,0.f);
    if (position < 0 || plan.frames <= 0) { reset(); return; }
    const auto range=plan.range(loop);
    if (loop) position=range.wrap(position);
    prime(plan,position,latency,loop);
    while (frames > 0 && position < range.end) {
        const int n=quantum(std::min(frames,range.end-position));
        process(plan,input,n,stereo,taps,busTaps);
        for(auto& tap:busTaps) if(tap) tap+=n*2;
        for(auto& tap:taps) if(tap) tap+=n*2;
        stereo += 2 * n;
        frames -= n;
        position += n;
        if (position==range.end && loop)position=range.first;
    }
    next = position;
}

Cue::Cue(const Song& source, int track, int pitch, int velocity, int rate) {
    if (track < 0 || track >= Master || pitch < LowestKey || pitch > HighestKey || velocity <= 0 ||
        rate < 8000 || rate > 192000) return;
    if(!source.tracks[track].active || source.tracks[track].sample.region || source.tracks[track].external.binding || source.tracks[track].ay.binding ||
       source.rack.instruments[track].midiPort)return; // No stale built-in preview.
    audio.resize(rate/5*2);
    if (source.rack == State{} && !source.tracks[track].sample.data && rate == Rate) {
        audition(source.tracks[track].source(track),pitch,velocity,0,int(audio.size()/2),audio.data());
        return;
    }
    Song preview=Song::blank();
    preview.activate(track);
    preview.rack.instruments[track]=source.rack.instruments[track];
    preview.rack.bus[track]=source.rack.bus[track];
    preview.rack.bus[Master]=source.rack.bus[Master];
    auto& routes=preview.rack.routing;
    const auto& graph=source.rack.routing;
    routes.groups=graph.groups;
    routes.masterPan=graph.masterPan;
    routes.outputs[track]=graph.outputs[track];
    for(int i=FirstBus;i<BusCount;++i) {
        routes.outputs[i]=graph.outputs[i];
        preview.rack.bus[i]=source.rack.bus[i];
    }
    auto& t = preview.tracks[track];
    t.generator=source.tracks[track].generator;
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
