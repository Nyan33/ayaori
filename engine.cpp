// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <tuple>

namespace ayaori {
Song::Song() {
    for (auto& track : tracks)
        for (auto& clip : track.clips) clip.id = nextId++;
}
void Song::duplicate(int track, int from) {
    auto& clips = tracks.at(track).clips;
    auto copy = clips.at(from);
    copy.id = nextId++;
    for (auto& note : copy.notes) note.id = nextId++;
    clips.at(1 - from) = std::move(copy);
    tracks[track].placements[1-from].source=tracks[track].placements[from].source;
}
SlideCapabilities slideCapabilities(const Song& s, int track) noexcept {
    if (track < 0 || track >= devices::Master || s.tracks[track].external.binding) return {};
    // The percussion generator has no sustained pitched oscillator. External
    // plug-ins must opt in via a proven per-note backend, never channel bend.
    if (s.rack.instruments[track].enabled || s.tracks[track].sample.data || track == 1 || track == 2)
        return {true,true,true,true};
    return {};
}
bool supportsSlides(const Song& s, int track) noexcept {
    return slideCapabilities(s,track).pitch;
}

bool Song::valid() const {
    if (!meter.valid() || master<0 || master>100 || !rack.valid() || bpm < 60 || bpm > 200 || nextId < 1 || nextId > 1000000000) return false;
    std::set<int> ids;
    auto fresh = [&](int id) { return id > 0 && id < nextId && ids.insert(id).second; };
    if (automation.size() > MaxAutomation) return false;
    for (auto& clip : automation) {
        if (!fresh(clip.id) || !clip.valid() || find(clip.target) != &clip) return false;
        if (isKinu(clip.target.param)&&!rack.instruments[clip.target.owner-1].kinu)return false;
    }
    for (int t = 0; t < int(tracks.size()); ++t) {
        const auto& track = tracks[t];
        if (!track.sample.valid() || !track.external.valid() || !track.externalFx.valid() || track.balance<0 || track.balance>100 ||
            !track.placements[0].valid(0) || !track.placements[1].valid(1)) return false;
        if (track.gain < 0 || track.gain > 100) return false;
        for (auto& clip : track.clips) {
            if (!fresh(clip.id) || clip.notes.size() > MaxNotes) return false;
            std::array<int, 64> voices{};
            for (auto& n : clip.notes) {
                if (!fresh(n.id) || n.pitch < 24 || n.pitch > 95 || n.velocity < 1 ||
                    n.velocity > 127 || n.tick < 0 || n.tick >= ClipTicks || n.tick % Step ||
                    n.length < Step || n.length % Step || n.length > ClipTicks - n.tick) return false;
                const auto caps = slideCapabilities(*this,t);
                if ((n.fine && !caps.fine) || n.fine < -1200 || n.fine > 1200 ||
                    (n.pan && !caps.pan) || n.pan < -100 || n.pan > 100) return false;
                int after = 0;
                for (const auto& g : n.slides) {
                    if (g.offset < after || g.offset > n.length || g.offset % Step ||
                        g.length < Step || g.length > n.length-g.offset || g.length % Step ||
                        (g.pitch != -1 && (!caps.pitch || g.pitch < 24 || g.pitch > 95)) ||
                        (g.fine && (!caps.fine || *g.fine < -1200 || *g.fine > 1200)) ||
                        (g.pan && (!caps.pan || *g.pan < -100 || *g.pan > 100)) ||
                        (g.volume && (!caps.volume || *g.volume < 0 || *g.volume > 127)) ||
                        (g.pitch == -1 && !g.fine && !g.pan && !g.volume)) return false;
                    after = g.offset + g.length;
                }
                for (int i = n.tick / Step; i < (n.tick + n.length) / Step; ++i)
                    if (++voices[i] > 12) return false;
            }
        }
    }
    return true;
}
bool History::commit(const Song& before) {
    if (before == song) return false;
    if (!song.valid()) { song = before; return false; }
    if (past.size() == 100) past.erase(past.begin());
    past.push_back(before);
    // Control thread only: adjacent knob edits share the immutable bank.
    // Avoid retaining 100 distinct large imports. Always keep the latest edit
    // undoable even if its three former banks exceed the history budget.
    std::set<const devices::SoundFont*> kept;
    for (auto& i : song.rack.instruments) if (i.font) kept.insert(i.font.get());
    size_t bytes = 0;
    for (size_t j = past.size(); j > 0; --j) {
        for (auto& i : past[j-1].rack.instruments) {
            if (i.font && kept.insert(i.font.get()).second) bytes += i.font->bytes().size();
        }
        if (bytes > devices::SoundFont::MaxFileBytes && j != past.size()) {
            past.erase(past.begin(),past.begin()+j);
            break;
        }
    }
    future.clear();
    return true;
}
bool History::undo() {
    if (past.empty()) return false;
    future.push_back(std::move(song));
    song = std::move(past.back()); past.pop_back(); return true;
}
bool History::redo() {
    if (future.empty()) return false;
    past.push_back(std::move(song));
    song = std::move(future.back()); future.pop_back(); return true;
}
Song demo() {
    Song s;
    auto add = [&](int track, int step, int len, int pitch, int velocity) {
        s.tracks[track].clips[0].notes.push_back({s.nextId++, step * Step, len * Step, pitch, velocity});
    };
    constexpr int root[] = {41, 44, 39, 37};
    constexpr int lead[][5] = {{60,63,65,68,67}, {63,67,68,72,70}, {67,65,63,62,58}, {61,65,68,67,63}};
    for (int bar = 0; bar < 4; ++bar) {
        int base = bar * 16;
        for (int i : {0, 7, 10}) add(0, base+i, 2, 36, i ? 93 : 119);
        for (int i : {4, 12}) add(0, base+i, 2, 38, 99);
        for (int i = 0; i < 16; i += 2) add(0, base+i, 1, 42, (i%4 ? 72 : 39));
        int bass = root[bar];
        add(1, base, 5, bass, 108); add(1, base+7, 2, bass+12, 72);
        add(1, base+10, 3, bass, 93); add(1, base+14, 2, bass+7, 78);
        constexpr int rhythm[] = {0, 3, 6, 10, 14}, length[] = {3, 2, 3, 4, 2};
        for (int j = 0; j < 5; ++j)
            add(2, base+rhythm[j], length[j], lead[bar][j], 105 - ((j*17+bar*7)%41));
    }
    for (int i = 0; i < 3; ++i) s.duplicate(i, 0);
    s.tracks[1].clips[1].notes.back().pitch = 41;
    auto& ending = s.tracks[2].clips[1].notes;
    ending.back().pitch = 65;
    ending[ending.size()-2].pitch = 72;
    return s;
}
int frameAt(int tick, int bpm, int rate) {
    return int((int64_t(tick) * rate * 60 + bpm * PPQ / 2) / (bpm * PPQ));
}
static constexpr double Tau = 6.283185307179586;
static Tone tone(int first, int end, int track, int pitch, double level) {
    return {first, end, track, pitch, level, Tau * 440.0 * std::exp2((pitch-69)/12.0)};
}
double PitchCurve::Segment::at(int age) const noexcept {
    if (age >= end) return phaseEnd + (age-end) * ratioEnd;
    const int n = age - first;
    return phase + ratio * (slope ? std::expm1(slope*n)/slope : n);
}

void PitchCurve::Expression::apply(double& left, double& right) const noexcept {
    const double full = std::max(left,right);
    if (pan > 0) {
        left *= 1-pan;
        right += (full-right)*pan;
    } else {
        right *= 1+pan;
        left += (full-left)*-pan;
    }
    left *= volume;
    right *= volume;
}

PitchCurve::Position PitchCurve::position(int age) const noexcept {
    auto it = std::upper_bound(segments.begin(),segments.end(),age,
        [](int f, const Segment& k){ return f < k.first; });
    if (it == segments.begin()) return {age * initialRatio,initialMix};
    const auto& g = *--it;
    if (age >= g.end) return {g.at(age),g.endMix};
    const double f = double(age-g.first)/(g.end-g.first);
    return {g.at(age),{std::lerp(g.startMix.volume,g.endMix.volume,f),
                       std::lerp(g.startMix.pan,g.endMix.pan,f)}};
}

double PitchCurve::at(int age) const noexcept { return position(age).phase; }

static std::shared_ptr<const PitchCurve> glide(const Note& n, int tick, int played, const ClockMap& clock) {
    if (n.slides.empty() && !n.fine && !n.pan) return {};
    auto curve = std::make_shared<PitchCurve>();
    const int first = clock.frame(tick);
    int key = n.pitch, fine = n.fine, pan = n.pan, volume = n.velocity;
    curve->initialRatio = std::exp2(fine / 1200.);
    curve->initialMix = {1,pan / 100.};
    for (const auto& g : n.slides) {
        // Repeat or placement boundaries can truncate a note, including the
        // middle of a slide. Keep its original slope and stop at note-off.
        const int span=std::min(g.length,played-g.offset);
        if (span<=0) break;
        const int start = tick + g.offset;
        const double pitch0 = key + fine / 100.;
        const double volume0 = volume, pan0 = pan;
        if (g.pitch != -1) key = g.pitch;
        fine = g.fine.value_or(fine);
        pan = g.pan.value_or(pan);
        volume = g.volume.value_or(volume);
        // The original note-on velocity selects the sample layer once. A
        // new volume only scales its amplitude; it cannot start another voice.
        const double pitch1 = key + fine / 100.;
        const int segment = clock.boundaries.empty() ? span : Step/4;
        for (int i = 0; i < span; i += segment) {
            const int a = clock.frame(start+i) - first;
            const int b = clock.frame(start+i+segment) - first;
            const double f = double(i+segment)/g.length;
            const double last = std::lerp(pitch0,pitch1,f);
            const double r0 = curve->segments.empty() ? curve->initialRatio : curve->segments.back().ratioEnd;
            const double r1 = std::exp2((last-n.pitch)/12.);
            const double slope = std::log(r1/r0)/(b-a);
            const auto prior = curve->position(a);
            const double phase = prior.phase;
            const double endPhase = phase + r0 * (slope ? std::expm1(slope*(b-a))/slope : b-a);
            PitchCurve::Expression mix{std::lerp(volume0,double(volume),f)/n.velocity,
                                       std::lerp(pan0,double(pan),f)/100.};
            curve->segments.push_back({a,b,phase,r0,slope,endPhase,r1,prior.expression,mix});
        }
    }
    return curve;
}

Plan compile(const Song& s, int rate) {
    if (!s.valid() || rate < 8000 || rate > 192000) throw std::invalid_argument("Invalid song or rate");
    Plan plan{};
    plan.rate = rate;
    plan.master=s.master;
    plan.rack=s.rack;
    plan.clock = timeline(s,rate);
    plan.frames = plan.clock.frame(SongTicks);
    for (int t = 0; t < 3; ++t) {
        auto& track = s.tracks[t];
        plan.samples[t] = track.sample;
        plan.usesVst[t]=bool(track.external.binding);
        plan.vstMix[t]=track.externalFx.enabled()?track.externalFx.mix:0;
        plan.vstGain[t]=track.mute?0:track.gain;
        plan.balance[t] = track.balance;
        if (track.mute && !s.find({Param::Mute,t+1})) continue;
        plan.gains[t] = levels(s,t,plan.clock);
        if(plan.usesVst[t])continue;
        if(plan.rack.instruments[t].kinu)plan.controls[t]=controls(s,t,plan.clock);
        forEachPlacedNote(s,t,[&](const Note& n,int tick,int length){
            int first=plan.clock.frame(tick),end=plan.clock.frame(tick+length);
            plan.events.push_back({first,t,n.pitch,n.id,true});
            plan.events.push_back({end,t,n.pitch,n.id,false});
            plan.tones.push_back(tone(first,end,t,n.pitch,(plan.gains[t].empty()?track.gain:100)*n.velocity/12700.0));
            plan.tones.back().velocity=n.velocity;
            plan.tones.back().glide=glide(n,tick,length,plan.clock);
        });
    }
    std::sort(plan.events.begin(), plan.events.end(), [](const Event& a, const Event& b) {
        return std::tie(a.frame, a.on, a.id) < std::tie(b.frame, b.on, b.id);
    });
    return plan;
}
// Each tone is a closed-form function of its age. Rendering the intersection
// [first,end) cannot accumulate phase drift, even across arbitrary partitions.
static void mix(const Tone& n, int pos, int count, float* out, int rate, const GainMap* gain=nullptr,
                const SampleSlot* instrument=nullptr, int balance=50, float* tap=nullptr) noexcept {
    float left=std::min(1.f,(100-balance)/50.f),right=std::min(1.f,balance/50.f);
    const int first = std::max(pos, n.first), end = std::min(pos + count, n.end);
    const double inv = 1.0 / rate;
    const Sample* sample=instrument ? instrument->data.get() : nullptr;
    const double ratio=sample?std::exp2((n.pitch-instrument->rootKey)/12.)*sample->rate/rate:1.;
    const GainTick* segment = nullptr;
    if (gain && !gain->empty()) {
        auto after = std::upper_bound(gain->begin(),gain->end(),first,
            [](int frame,const GainTick& g){return frame < g.first;});
        segment = &*(after-1);
    }
    for (int i = first; i < end; ++i) {
        uint32_t age = uint32_t(i - n.first);
        double t = age * inv, phase = t * n.radians;
        double sampleAge=age;
        double panL=(!sample && n.track==2) ? .82f : 1.f;
        double panR=(!sample && n.track==1) ? .92f : 1.f;
        if (n.glide) {
            const auto expr=n.glide->position(int(age));
            sampleAge=expr.phase;
            phase=sampleAge*inv*n.radians;
            expr.expression.apply(panL,panR);
        }
        double x=0;
        if(sample) {
            if(sampleAge*ratio>=sample->frames())break;
        } else if (n.track == 0) {
            uint32_t r = age * 0x9e3779b9u;
            r = (r ^ (r >> 16)) * 0x85ebca6bu;
            double noise = double(r >> 8) / 8388608.0 - 1.0;
            if (n.pitch <= 36)
                x = .78 * std::sin(Tau * (50*t + 1.9*(1-std::exp(-53*t)))) * std::exp(-15*t);
            else if (n.pitch <= 40)
                x = (.46*noise + .22*std::sin(Tau*186*t)) * std::exp(-24*t);
            else x = .34 * noise * std::exp(-78*t);
        } else if (n.track == 1) {
            x = (.43 * std::sin(phase) + .11 * std::sin(phase*2)) * std::exp(-1.9*t);
        } else {
            x = (.31 * std::sin(phase) + .1 * std::sin(phase*2.002) + .052 * std::sin(phase*3))
                * (.24 + .76*std::exp(-6*t));
        }
        double envelope = std::min({1.0, t * (n.track == 0 ? 1500 : 240), (n.end-i)*inv*70});
        float scale=1.f;
        if (segment) {
            if (i >= segment[1].first) ++segment; // One sentinel at song end.
            scale = segment->gain + (i-segment->first)*segment->slope;
        }
        float l,r;
        if(sample){
            float value=scale*float(n.level*std::min(1.,(n.end-i)*inv*200));
            l=sample->at(sampleAge*ratio,0)*value*float(panL)*left;
            r=sample->at(sampleAge*ratio,1)*value*float(panR)*right;
        }else{
            float value=float(x*envelope*n.level)*scale;
            l=value*float(panL)*left;
            r=value*float(panR)*right;
        }
        out[2*(i-pos)]+=l;out[2*(i-pos)+1]+=r;
        if(tap){tap[2*(i-pos)]+=l;tap[2*(i-pos)+1]+=r;}
    }
}
// Cached worker output is an absolute timeline, not a pitched sample instrument.
static void mixExternal(const Plan& p,int t,int pos,int count,float* out,float* tap) noexcept {
    const auto* pcm=p.vstAudio[t].get();if(!pcm)return;
    const auto& g=p.gains[t];
    const GainTick* seg=nullptr;
    if(!g.empty()){
        const auto after=std::upper_bound(g.begin(),g.end(),pos,[](int frame,const GainTick& v){return frame<v.first;});
        seg=&*(after-1);
    }
    const float l=std::min(1.f,(100-p.balance[t])/50.f),r=std::min(1.f,p.balance[t]/50.f);
    const double ratio=double(pcm->rate)/p.rate;
    for(int i=0;i<count;++i){
        const int frame=pos+i;
        float gain=p.vstGain[t]*.01f;
        if(seg){
            while(seg+1<g.data()+g.size() && frame>=(seg+1)->first)++seg;
            gain=seg->gain+(frame-seg->first)*seg->slope;
        }
        const float left=pcm->at(frame*ratio,0)*gain*l,right=pcm->at(frame*ratio,1)*gain*r;
        out[2*i]+=left;out[2*i+1]+=right;
        if(tap){tap[2*i]+=left;tap[2*i+1]+=right;}
    }
}
void render(const Plan& p, int pos, int frames, float* out, bool loop) noexcept {
    renderBuses(p,pos,frames,out,{},loop);
}
void renderBuses(const Plan& p,int pos,int frames,float* out,std::array<float*,3> taps,bool loop) noexcept {
    if(frames<=0)return;
    std::fill_n(out, 2 * frames, 0.f);
    for(auto tap:taps)if(tap)std::fill_n(tap,2*frames,0.f);
    if (pos < 0 || p.frames <= 0) return;
    if (loop) pos %= p.frames;
    while (frames > 0 && pos < p.frames) {
        int count = std::min(p.frames - pos, frames);
        for (auto& n : p.tones)
            if (n.first < pos + count && n.end > pos) mix(n,pos,count,out,p.rate,&p.gains[n.track],&p.samples[n.track],p.balance[n.track],taps[n.track]);
        for(int t=0;t<3;++t)if(p.usesVst[t])mixExternal(p,t,pos,count,out,taps[t]);
        if(p.master!=100)for(int i=0;i<2*count;++i)out[i]*=p.master*.01f;
        if (!loop) break;
        pos = 0; out += count * 2; frames -= count;
        for(auto& tap:taps)if(tap)tap+=2*count;
    }
}
void renderTrack(const Plan& p,int track,int pos,int frames,float* out,float* drySum) noexcept {
    if(frames<=0)return;
    std::fill_n(out,2*frames,0.f);
    if(track<0 || track>=3 || pos<0 || pos>=p.frames)return;
    int count=std::min(p.frames-pos,frames);
    if(p.usesVst[track]){mixExternal(p,track,pos,count,out,drySum);return;}
    for(const auto& n:p.tones)if(n.track==track && n.first<pos+count && n.end>pos)
        mix(n,pos,count,out,p.rate,&p.gains[track],&p.samples[track],p.balance[track],drySum);
}
void audition(const Plan& p,int track,int pitch,int vel,int age,int count,float* stereo) noexcept {
    if(track>=0 && track<3 && !p.usesVst[track])
        mix(tone(0,p.rate/5,track,pitch,vel/160.),age,count,stereo,p.rate,nullptr,&p.samples[track]);
}
void audition(int track, int pitch, int vel, int age, int count, float* stereo) noexcept {
    mix(tone(0, Rate/5, track, pitch, vel/160.0), age, count, stereo, Rate);
}
int16_t quantize(float sample) noexcept {
    return int16_t(std::clamp(sample, -1.f, 1.f) * 32767.f);
}
}
