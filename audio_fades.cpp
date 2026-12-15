// SPDX-License-Identifier: GPL-3.0-only
#include "audio_fades.hpp"
#include "engine.hpp"
#include <cmath>
#include <stdexcept>

namespace ayaori {
float FadeEdge::value(int distance) const noexcept {
    if(!frames || distance>=frames)return 1.f;
    if(frames==1)return partner>=0 ? .5f : 0.f;
    if(distance<=0)return 0.f;
    if(distance==frames-1)return 1.f;
    // Rational bend: finite at either extreme and exactly complementary
    // for paired (+t, -t) curves. No pow() per sample in the audio callback.
    double x=double(distance)/(frames-1);
    if(tension){
        const double k=1.+std::abs(tension)*.09;
        x=tension>0 ? k*x/(1.+(k-1.)*x) : x/(k-(k-1.)*x);
    }
    return float(smooth?x*x*(3.-2.*x):x);
}
LaneFades::LaneFades(const Track& track,const ClockMap& time,bool automatic)
    :count(track.audioCount()){
    if(count<1 || count>MaxAudioClips)throw std::invalid_argument("Invalid audio clip count");
    clips.resize(count);order.resize(count);
    std::vector<int> cuts;cuts.reserve(2*count);
    for(int i=0;i<count;++i){
        order[i]=i;
        const auto& slot=track.audioAt(i);
        auto& c=clips[i];
        c.span=audioSpan(slot,time);
        if(!c.span.valid())throw std::invalid_argument("Invalid clip range");
        cuts.push_back(c.span.first);cuts.push_back(c.span.end);
        for(int side:{0,1}){
            const auto& f=slot.region->fades[side];
            auto& e=c.edge[side];
            e.smooth=f.smooth;e.tension=f.tension;
            if(f.duration>0)e.frames=std::clamp(int(std::llround(double(f.duration)*time.rate/FadeRate)),
                                                1,c.span.end-c.span.first);
        }
    }
    // Start time wins; put the longer bed underneath for equal starts.
    // Stable storage order breaks identical-span ties without changing IDs.
    std::sort(order.begin(),order.begin()+count,[&](int a,int b){
        const auto& x=clips[a].span;
        const auto& y=clips[b].span;
        if(x.first!=y.first)return x.first<y.first;
        if(x.end!=y.end)return x.end>y.end;
        return a<b;
    });
    // A lower_bound finds the active set on seek. There is no per-sample
    // scan of a long playlist, and no dynamic storage in the audio callback.
    std::sort(cuts.begin(),cuts.end());
    cuts.erase(std::unique(cuts.begin(),cuts.end()),cuts.end());
    for(size_t p=1;p<cuts.size();++p){
        FadeSlice part{cuts[p-1],cuts[p]};
        for(int i:order)if(clips[i].span.first<=part.first && part.first<clips[i].span.end){
            if(part.count>=MaxLaneVoices)throw std::invalid_argument("Audio clip polyphony exceeded");
            part.active[part.count++]=i;
        }
        if(part.count)slices.push_back(part);
    }
    if(!automatic)return;
    const auto follows=[&](int index,int side){
        return track.audioAt(index).region->fades[side].duration<0;
    };
    int bed=order[0];
    for(int n=1;n<count;++n){
        const int i=order[n];
        auto& prior=clips[bed];
        auto& next=clips[i];
        const int overlap=prior.span.end-next.span.first;
        if(overlap<=0){bed=i;continue;} // adjacent clips are not overlapping
        next.parent=bed;
        if(next.span.end<prior.span.end){
            // A punch-in returns to the underlying signal. Reserve the middle
            // half for the insert instead of crossfading for its whole length.
            next.contained=true;
            const int length=next.span.end-next.span.first;
            const int ramp=length<3?0:std::max(2,(length+2)/4);
            if(follows(i,0) && next.span.first>prior.span.first)next.edge[0].frames=ramp;
            if(follows(i,1))next.edge[1].frames=ramp;
        }else{
            if(follows(bed,1)){
                prior.edge[1].frames=overlap;
                prior.edge[1].partner=i;
            }
            if(follows(i,0)){
                next.edge[0].frames=overlap;
                next.edge[0].partner=bed;
            }
            bed=i;
        }
    }
}
FadeLevels LaneFades::levels(const FadeSlice& slice,int frame) const noexcept {
    FadeLevels levels{};
    float remaining=1;
    for(int n=slice.count-1;n>=0 && remaining>0;--n){
        const int i=slice.active[n];
        const auto& c=clips[i];
        if(frame<c.span.first || frame>=c.span.end)continue;
        // An automatic exit attenuates the entire existing mix, not just
        // the immediately preceding clip. Three-way overlaps stay at unity.
        const float own=c.gain(0,frame)*(c.edge[1].partner<0?c.gain(1,frame):1.f);
        levels[n]=own*remaining;
        if(c.contained)remaining*=1.f-own;
        else if(c.parent>=0 && clips[c.parent].edge[1].partner==i)
            remaining*=clips[c.parent].gain(1,frame);
    }
    return levels;
}
float LaneFades::gain(int clip,int frame) const noexcept {
    auto slice=std::lower_bound(slices.begin(),slices.end(),frame,
        [](const FadeSlice& s,int f){return s.end<=f;});
    if(slice==slices.end() || frame<slice->first)return 0.f;
    for(int n=0;n<slice->count;++n)if(slice->active[n]==clip)return levels(*slice,frame)[n];
    return 0.f;
}
}
