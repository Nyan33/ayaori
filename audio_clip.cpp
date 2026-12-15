// SPDX-License-Identifier: GPL-3.0-only
#include "audio_clip.hpp"
#include "engine.hpp"
#include <cmath>

namespace ayaori {
bool SampleSlot::valid() const noexcept {
    if(!data)return rootKey==60 && !first && !last && !region;
    if(!data->valid() || rootKey<24 || rootKey>95 || first<0 ||
       first>=end() || end()>data->frames())return false;
    if(!region)return true;
    const auto& r=*region;
    if(!r.fades[0].valid() || !r.fades[1].valid())return false;
    if(r.tick<0 || r.tick>=MaxSongTicks || r.tick%Step ||
       (r.mode!=AudioMode::Stretch && r.mode!=AudioMode::Resample && r.mode!=AudioMode::Vocal) ||
       (r.mode!=AudioMode::Vocal && r.formant) || r.formant<-1200 || r.formant>1200 ||
       r.cents<-1200 || r.cents>1200 || r.repeats<1 || r.repeats>32)return false;
    switch(r.fit){
    case AudioFit::Original:return !r.amount;
    case AudioFit::SourceBpm:return r.amount>=2000 && r.amount<=40000;
    case AudioFit::Beats:return r.amount>=1 && r.amount<=128*PPQ;
    case AudioFit::Seconds:return r.amount>=1 && r.amount<=120000;
    }
    return false;
}
static double exactFrame(const ClockMap& time,int tick) noexcept {
    if(time.boundaries.empty())return double(tick)*time.rate*60/(time.bpm*PPQ);
    const auto it=std::upper_bound(time.boundaries.begin(),time.boundaries.end(),tick,
        [](int t,const TempoSegment& k){return t<k.tick;});
    return std::prev(it)->at(tick,time.rate);
}
int AudioSpan::boundary(const ClockMap& time,int repeat) const noexcept {
    if(ticks)return time.frame(firstTick+ticks*repeat);
    // Round absolute boundaries, not two separately rounded intervals. At
    // 44.1 kHz a sixteenth at 120 BPM spans 5512.5 frames: adding 5513 to
    // an already rounded-up origin would put the end outside the project.
    return int(std::llround(exactFrame(time,firstTick)+period*repeat));
}
AudioSpan audioSpan(const SampleSlot& source,const ClockMap& time) noexcept {
    if(!source.region || !source.valid())return {};
    const auto& r=*source.region;
    const double seconds=double(source.frames())/source.data->rate;
    AudioSpan span;
    span.firstTick=r.tick;span.first=time.frame(r.tick);
    switch(r.fit){
    case AudioFit::Beats:span.ticks=r.amount;break;
    case AudioFit::SourceBpm:
        span.ticks=std::max(1,int(std::lround(seconds*r.amount*PPQ/6000.)));
        break;
    case AudioFit::Seconds:span.period=double(time.rate)*r.amount/1000.;break;
    case AudioFit::Original:
        span.period=double(source.frames())*time.rate/source.data->rate;
        if(r.mode==AudioMode::Resample)span.period/=std::exp2(r.cents/1200.);
        break;
    }
    if(span.ticks){
        span.endTick=r.tick+span.ticks*r.repeats;
        if(span.endTick>time.endTick)return {};
        span.end=time.frame(span.endTick);
    }else{
        span.period=std::max(1.,span.period);
        const double finish=exactFrame(time,r.tick)+span.period*r.repeats;
        // A rounded frame can land exactly on a tick while its unrounded
        // origin lies just beyond. Retain the last fraction for other rates.
        constexpr double epsilon=.000001;
        if(finish>exactFrame(time,time.endTick)+epsilon)return {};
        span.end=span.boundary(time,r.repeats);
        const int tick=time.tick(span.end);
        span.endTick=tick+(exactFrame(time,tick)+epsilon<finish);
    }
    return span;
}
int audioHorizon(const Song& song){
    std::optional<ClockMap> clock;
    int end=0;
    for(const auto& track:song.tracks)if(track.active && track.sample.region){
        if(!clock)clock=timelineRange(song,192000,MaxSongTicks);
        std::vector<std::pair<int,int>> changes;
        for(int i=0;i<track.audioCount();++i){
            const auto span=audioSpan(track.audioAt(i),*clock);
            if(!span.valid())return -1;
            end=std::max(end,span.endTick);
            if(track.audioCount()>MaxLaneVoices){
                // Starts are integral ticks. The exact end rounds up to
                // endTick so a one-frame overlap at an unusual export rate
                // cannot slip through a check at a different sample rate.
                changes.emplace_back(span.firstTick,1);changes.emplace_back(span.endTick,-1);
            }
        }
        std::sort(changes.begin(),changes.end()); // release before attack
        int active=0;
        for(const auto& event:changes){
            active+=event.second;
            if(active>MaxLaneVoices)return -1;
        }
    }
    return (end+Step-1)/Step*Step;
}
}
