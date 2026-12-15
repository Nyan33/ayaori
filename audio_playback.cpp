// SPDX-License-Identifier: GPL-3.0-only
#include "audio_clip.hpp"
#include "audio_fades.hpp"
#include "engine.hpp"
#include "vocal_envelope.hpp"
#include <array>
#include <cmath>
#include <mutex>
#include <stdexcept>

namespace ayaori {
namespace {
// Absolute positions, not accumulated resampler phase: a seek and an export
// block always evaluate exactly the same sample. No mono-downmix detection:
// a polarity-inverted stereo track still has useful timing information.
struct Run {
    int first,end,firstTick;
    double step;
};
// Analysis stores grain addresses, not another decoded or rendered recording.
// Adjacent grains read the two channels at identical positions. Onsets start
// a new section; a grain never borrows the next drum hit or the previous cut.
struct Blend {
    int first,end,low,high;
    double left,right;
};
std::vector<int> attacks(const SampleSlot& slot){
    std::vector<int> cuts{0};
    const int window=std::max(1,slot.data->rate/500);
    float recent=0;
    for(int start=0;start<slot.frames() && cuts.size()<512;start+=window){
        const int stop=std::min(start+window,slot.frames());
        const auto level=[&](int i){
            const auto* p=slot.data->pcm.data()+(slot.first+i)*slot.data->channels;
            return std::max(std::abs(int(p[0])),std::abs(int(p[slot.data->channels-1])));
        };
        int peak=0;
        for(int i=start;i<stop;++i)peak=std::max(peak,level(i));
        if(peak>std::max(320.f,3.8f*recent) && start-cuts.back()>=5*window){
            int i=start;
            while(i<stop && level(i)<peak*.12f)++i;
            if(i<stop)cuts.push_back(i);
        }
        recent=std::max(float(peak),recent*.78f);
    }
    cuts.push_back(slot.frames());
    return cuts;
}
// Phase-coherent overlap search at synthesis time scale. Compare leading
// and trailing windows jointly, never a left+right sum that could cancel.
double alignGrain(const SampleSlot& sample,int low,int high,double left,double ideal,
                  double delta,double radius,int limit){
    const auto& pcm=sample.data->pcm;
    const auto channels=sample.data->channels;
    const int count=24;
    std::array<int,count> distance{};
    std::array<float,count*2> reference{};
    double power=0;
    for(int k=0;k<count;++k){
        // Concentrate the measurements around the centre of the overlap.
        const auto d=int(std::lround((k+4)*delta/(count+8)));
        distance[k]=d;
        int pos=int(std::lround(left+delta))-d;
        if(pos<low || pos>=high)continue;
        for(int ch=0;ch<channels;++ch){
            const float v=pcm[(sample.first+pos)*channels+ch];
            reference[k*channels+ch]=v;power+=v*v;
        }
    }
    if(power<1 || radius<1)return ideal;
    auto score=[&](int offset){
        const int base=int(std::lround(ideal))+offset;
        if(base<low || base>=limit)return -2.;
        double inner=0,energy=0;
        for(int k=0;k<count;++k){
            const int pos=base-distance[k];
            if(pos<low || pos>=high)continue;
            for(int ch=0;ch<channels;++ch){
                const float v=pcm[(sample.first+pos)*channels+ch];
                inner+=v*reference[k*channels+ch];energy+=v*v;
            }
        }
        return inner/std::sqrt(power*energy+1.)-.004*(offset/radius)*(offset/radius);
    };
    int best=0;
    double peak=score(0);
    auto check=[&](int offset){
        const double value=score(offset);
        if(value>peak){best=offset;peak=value;}
    };
    int step=std::max(1,int(radius/60));
    for(int i=step;i<=radius;i+=step){check(i);check(-i);}
    // A strong upper partial can fit between candidates of the coarse
    // search. Refine globally before committing to a local peak.
    if(step>1 && peak<.97){
        step=std::max(1,step/3);
        for(int i=step;i<=radius;i+=step){check(i);check(-i);}
    }
    const int coarse=best;
    for(int i=1;i<step;++i){check(coarse+i);check(coarse-i);}
    if(peak<=0)return ideal;
    // Keep fractional phase at 44.1 kHz and non-integer transpositions.
    const double a=score(best-1),b=score(best+1);
    const double slope=2.*peak-a-b;
    const double fraction=slope>1e-8?std::clamp(.5*(b-a)/slope,-.5,.5):0.;
    const double previous=left+delta;
    return std::clamp(std::round(ideal)+best+fraction+(previous-std::round(previous)),
                      double(low),double(high-1));
}
double beatAt(const ClockMap& time,int frame) noexcept {
    const auto tick=time.tick(frame);
    const int first=time.frame(tick);
    return tick+double(frame-first)/std::max(1,time.frame(tick+1)-first);
}
}
class AudioPlayback {
public:
    // A lane references once-prepared dry clips. Changing a handle shares
    // analysis and never copies a recording or re-runs the vocal processor.
    std::vector<AudioPlaybackPtr> sources;
    std::optional<LaneFades> fades;
    AudioPlayback()=default;
    SampleSlot sample;
    ClockMap clock;
    AudioSpan span;
    std::array<Run,32> runs{};
    std::vector<Blend> grains;
    VocalBuffer colour;
    double pitchStep=1.;
    AudioPlayback(const SampleSlot& slot,const ClockMap& time)
        :sample(slot),clock(time),span(audioSpan(slot,time)){
        if(!span.valid())throw std::invalid_argument("Audio clip exceeds timeline");
        const auto& r=*slot.region;
        for(int i=0;i<r.repeats;++i){
            const int a=span.boundary(clock,i),b=span.boundary(clock,i+1);
            // Bound to beats/seconds, Resample derives the pitch from length.
            // Switching back to Original restores the untouched manual pitch.
            runs[i]={a,b,r.tick+i*span.ticks,slot.frames()/(span.ticks ? double(b-a) : span.period)};
        }
        pitchStep=std::exp2(r.cents/1200.)*slot.data->rate/clock.rate;
        // Pitching a recording moves its envelope by the same amount. Undo
        // this motion in source space, then add the user's requested shift.
        if(r.mode==AudioMode::Vocal)colour=vocalEnvelope(sample,r.formant-r.cents);
        if(r.mode!=AudioMode::Resample &&
           (r.cents || (span.ticks && !clock.boundaries.empty()) ||
            std::abs(runs.front().step-pitchStep)>1e-9))analyse();
    }
    float at(double position,int channel) const noexcept {
        if(!colour)return sample.read(position,channel);
        if(!(position>=0 && position<sample.frames()))return 0;
        const int ch=sample.data->channels,frame=int(position);
        const auto* in=colour->data()+frame*ch+(ch==1?0:channel);
        return std::lerp(*in,frame+1<sample.frames()?in[ch]:0.f,float(position-frame));
    }
    int outputFor(const Run& run,int cut) const noexcept {
        if(!cut)return run.first;
        if(cut==sample.frames())return run.end;
        const double part=double(cut)/sample.frames();
        if(!span.ticks || clock.boundaries.empty())return run.first+int(std::lround(part*(run.end-run.first)));
        const double tick=run.firstTick+span.ticks*part;
        const int lo=int(tick);
        return int(std::lround(std::lerp(double(clock.frame(lo)),double(clock.frame(lo+1)),tick-lo)));
    }
    void analyse(){
        const auto cuts=attacks(sample);
        const int hop=std::max(clock.rate/64,1+(span.end-span.first)/16384);
        grains.reserve((span.end-span.first)/hop+cuts.size()*sample.region->repeats);
        for(int pass=0;pass<sample.region->repeats;++pass){
            const auto& run=runs[pass];
            for(size_t n=1;n<cuts.size();++n){
                const int low=cuts[n-1],high=cuts[n];
                int a=outputFor(run,low);
                const int stop=outputFor(run,high);
                double left=low;
                const double radius=std::min(sample.data->rate*.011,double(high-low)*.25);
                // Explicit half-open spans bound every read after a seek.
                while(a<stop){
                    const int b=std::min(a+hop,stop);
                    const double delta=(b-a)*pitchStep;
                    const double aim=b==stop ? double(high) : std::clamp(position(run,b),double(low),double(high));
                    // Keep enough read headroom for the next fade even when a
                    // phase match lands close to the right edge of a cut.
                    const int reserve=std::min((high-low)/4,int(.45*pitchStep*std::min(hop,stop-b)));
                    const double anchor=alignGrain(sample,low,high,left,aim,delta,radius,high-reserve);
                    grains.push_back({a,b,low,high,left,anchor-delta});
                    a=b;left=anchor;
                }
            }
        }
    }
    void stretch(int frame,int stop,float* stereo) const noexcept {
        auto it=std::lower_bound(grains.begin(),grains.end(),frame,
            [](const Blend& g,int sample){return g.end<=sample;});
        for(;it!=grains.end() && it->first<stop;++it){
            const auto& g=*it;
            const double enter=std::max(0.,(g.low-g.right)/pitchStep);
            const double exit=std::min(double(g.end-g.first),(g.high-g.left)/pitchStep);
            const double width=std::max(1.,exit-enter);
            for(int f=std::max(frame,g.first);f<std::min(stop,g.end);++f){
                const double delta=(f-g.first)*pitchStep;
                const auto a=g.left+delta,b=g.right+delta;
                const bool validA=a>=g.low && a<g.high,validB=b>=g.low && b<g.high;
                if(!validA && !validB)continue;
                const double t=std::clamp((f-g.first-enter)/width,0.,1.);
                const float w=!validB?0.f:!validA?1.f:float(t*t*(3.-2.*t));
                const auto read=[&](double pos,int ch){
                    if(pos>=g.high-1)return at(g.high-1,ch)*float(g.high-pos);
                    return at(pos,ch);
                };
                for(int ch=0;ch<2;++ch){
                    const float x=validA?read(a,ch):0.f,y=validB?read(b,ch):0.f;
                    stereo[2*(f-frame)+ch]=std::lerp(x,y,w);
                }
            }
        }
    }
    bool matches(const SampleSlot& slot,const ClockMap& time) const noexcept {
        return span.endTick<=time.endTick && sample.data==slot.data && sample==slot && clock.rate==time.rate &&
               clock.bpm==time.bpm && clock.boundaries==time.boundaries;
    }
    double position(const Run& run,int frame) const noexcept {
        if(!span.ticks || clock.boundaries.empty())return (frame-run.first)*run.step;
        return (beatAt(clock,frame)-run.firstTick)*sample.frames()/span.ticks;
    }
};
static AudioPlaybackPtr prepareSource(SampleSlot slot,const ClockMap& clock){
    if(slot.region){slot.region->fades={};slot.region->label.clear();}
    // Off-callback weak cache. No ownership of old recordings after their
    // last plan dies; gain/pan/insert changes reuse the existing analysis.
    // A worker can warm this weak cache before applying a long edit. Both
    // the UI and worker release the guard before doing any analysis.
    static std::array<std::weak_ptr<const AudioPlayback>,MaxAudioClips> cache;
    static size_t next=0;
    static std::mutex guard;
    {
        const std::lock_guard lock(guard);
        for(const auto& weak:cache)if(auto p=weak.lock();p && p->matches(slot,clock))return p;
    }
    auto p=std::make_shared<const AudioPlayback>(slot,clock);
    const std::lock_guard lock(guard);
    cache[next++%cache.size()]=p;
    return p;
}
AudioPlaybackPtr prepareLane(const Track& track,const ClockMap& clock,bool automatic){
    if(track.audioCount()==1 && track.sample.region->fades==std::array<AudioFade,2>{})
        return prepareSource(track.sample,clock);
    auto lane=std::make_shared<AudioPlayback>();
    const auto& map=lane->fades.emplace(track,clock,automatic);
    lane->span=map.clips[0].span;
    lane->sources.reserve(map.count);
    for(int i=0;i<map.count;++i){
        const auto& range=map.clips[i].span;
        lane->span.first=std::min(lane->span.first,range.first);
        lane->span.end=std::max(lane->span.end,range.end);
        lane->span.firstTick=std::min(lane->span.firstTick,range.firstTick);
        lane->span.endTick=std::max(lane->span.endTick,range.endTick);
        lane->sources.push_back(prepareSource(track.audioAt(i),clock));
    }
    return lane;
}
AudioPlaybackPtr prepareAudio(const SampleSlot& slot,const ClockMap& clock){
    if(!slot.region || slot.region->fades==std::array<AudioFade,2>{})return prepareSource(slot,clock);
    Track one;one.sample=slot;
    return prepareLane(one,clock,false); // isolated audition retains the two manual fades
}
AudioSpan audioRange(const AudioPlayback& p) noexcept {return p.span;}
void readAudio(const AudioPlayback& p,int frame,int count,float* stereo) noexcept {
    if(count<=0)return;
    std::fill_n(stereo,size_t(count)*2,0.f);
    if(frame<0 || frame>=p.span.end)return;
    const int stop=frame+std::min(count,p.span.end-frame);
    if(stop<=p.span.first)return;
    if(p.fades){
        const auto& map=*p.fades;
        auto it=std::lower_bound(map.slices.begin(),map.slices.end(),frame,
            [](const FadeSlice& s,int f){return s.end<=f;});
        constexpr int block=64;
        std::array<FadeLevels,block> weights;
        std::array<float,2*block> dry;
        for(;it!=map.slices.end() && it->first<stop;++it){
            const int last=std::min(stop,it->end);
            for(int at=std::max(frame,it->first);at<last;at+=block){
                const int n=std::min(block,last-at);
                for(int f=0;f<n;++f)weights[f]=map.levels(*it,at+f);
                for(int k=0;k<it->count;++k){
                    readAudio(*p.sources[it->active[k]],at,n,dry.data());
                    for(int f=0;f<n;++f){
                        const int j=2*(at+f-frame);
                        stereo[j]+=dry[2*f]*weights[f][k];
                        stereo[j+1]+=dry[2*f+1]*weights[f][k];
                    }
                }
            }
        }
        return;
    }
    if(!p.grains.empty()){p.stretch(frame,stop,stereo);return;}
    for(int i=0;i<p.sample.region->repeats;++i){
        const auto& run=p.runs[i];
        if(run.end<=frame)continue;
        if(run.first>=stop)break;
        for(int f=std::max(frame,run.first);f<std::min(stop,run.end);++f){
            const auto source=p.position(run,f);
            stereo[2*(f-frame)]=p.at(source,0);
            stereo[2*(f-frame)+1]=p.at(source,1);
        }
    }
}
}
