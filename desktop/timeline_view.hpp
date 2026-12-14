// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../automation.hpp"
#include "../meter.hpp"
#include <algorithm>
#include <cmath>

namespace ui {
// Always align visible marks to the signature that owns them. At Fit Song
// density a single pixel may contain many beats; do not paint thousands
// of one-pixel lines on top of each other and bury the actual arrangement.
template<class Callback>
void eachGridMark(const ayaori::Meter& meter,int first,int length,int width,Callback mark){
    const int end=std::min(first+length,ayaori::MaxSongTicks);
    const double unit=double(width)/length;
    for(size_t i=0;i<meter.points.size();++i){
        const auto& sig=meter.points[i];
        if(sig.tick>=end)break;
        const int stop=i+1<meter.points.size()?std::min(end,meter.points[i+1].tick):end;
        if(stop<=first)continue;
        int skip=unit*ayaori::Step>=7?ayaori::Step:
            unit*sig.beatTicks()>=7?sig.beatTicks():sig.barTicks();
        while(skip*unit<7 && skip<ayaori::MaxSongTicks)skip*=2;
        const int origin=sig.tick+std::max(0,(first-sig.tick+skip-1)/skip)*skip;
        for(int tick=origin;tick<stop;tick+=skip)mark(tick,sig,stop);
    }
}

// A page is editor state, never song length or playback range. A pan
// may start between grid marks. Snap musical edits in song coordinates,
// never relative to the scrolled left edge.
struct TimelineView {
    static constexpr int page=ayaori::SongTicks,step=ayaori::Step;
    const int limit;
    int first=0,length=page,extent=2*page;
    explicit TimelineView(int maximum):limit(maximum){}
    int end() const noexcept {return first+length;}
    int pixel(int tick,int span) const noexcept {
        return int(std::lround((double(tick)-first)*span/length));
    }
    int tick(int x,int span,int unit=step) const noexcept {
        const double ratio=std::clamp(x/double(std::max(1,span)),0.,1.);
        return std::clamp(int(std::lround((first+ratio*length)/unit))*unit,0,limit);
    }
    // Leave three fifths ahead. Move by the exact delta in song ticks,
    // never round to a grid cell or hop to a new page. A loop restart can
    // return us to the left even when the previous cursor was still visible.
    int followStart(int tick,int previous) const noexcept {
        if(tick<0)return first;
        const int next=std::clamp(tick-length*2/5,0,limit-length);
        return (tick<first || tick<previous)?next:std::max(first,next);
    }
    void position(int start) noexcept {
        first=std::clamp(start,0,limit-length);
    }
    // Reserve room to drag beyond the last event without creating trailing
    // audio. Never increase a scrollbar's range while its thumb is held.
    void extend(int occupied,bool held=false) noexcept {
        if(!held)extent=std::min(limit,((std::max({extent,occupied+length,end()+length})+step-1)/step)*step);
    }
    void zoom(int anchor,int span,bool in) noexcept {
        const int focus=tick(anchor,span,1);
        const double u=std::clamp(anchor/double(std::max(1,span)),0.,1.);
        length=std::clamp(in?(length/step+1)/2*step:length*2,16*step,limit);
        position(int(std::lround((focus-u*length)/step))*step);
        extent=0;extend(0);
    }
    void fit(int duration) noexcept {
        first=0;length=std::clamp((duration+step-1)/step*step,16*step,limit);
        extent=0;extend(0);
    }
    void reset() noexcept {fit(page);}
};
}
