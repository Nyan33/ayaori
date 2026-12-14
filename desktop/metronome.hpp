// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../engine.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace ui {
// A soft wooden tick and a higher downbeat. Construct both shapes once
// on the UI thread, not in the real-time sink or a global renderer.
class Metronome {
    static constexpr int length=ayaori::Rate*18/1000;
    std::array<float,length> normal{},accent{};
public:
    Metronome(){
        const auto knock=[](double t,double hz){
            const auto phase=2*std::numbers::pi*t*hz;
            const auto attack=std::min(1.,t/.00030);
            const auto release=std::clamp((.018-t)/.003,0.,1.);
            return attack*release*std::exp(-t*315.)*
                (std::sin(phase)+.28*std::sin(phase*2.39)*std::exp(-t*450.));
        };
        for(int i=0;i<length;++i){
            const double t=(i+.5)/ayaori::Rate;
            normal[i]=float(.104*knock(t,1140.));
            accent[i]=float(.155*knock(t,1710.));
        }
    }
    // Position is the *audible* cursor. Visit only signatures/beats that
    // touch this contiguous span, starting with a possible partial tick.
    // Reconstruct from the song clock instead of accumulating an estimated
    // samples-per-beat: seeks, tempo ramps and loop wraps cannot drift.
    void mix(const ayaori::ClockMap& clock,const ayaori::Meter& meter,
             int position,int frames,float* stereo)const noexcept{
        const int stop=position+frames;
        const int here=clock.tick(position);
        const auto* sig=&meter.at(here);
        const auto* end=meter.points.data()+meter.points.size();
        int tick=here-(here-sig->tick)%sig->beatTicks();
        while(tick<clock.endTick){
            const int origin=clock.frame(tick);
            if(origin>=stop)break;
            const auto& click=(tick-sig->tick)%sig->barTicks()==0?accent:normal;
            const int last=std::min(stop,origin+length);
            for(int frame=std::max(position,origin);frame<last;++frame){
                const int offset=2*(frame-position);
                stereo[offset]+=click[frame-origin];
                stereo[offset+1]+=click[frame-origin];
            }
            tick+=sig->beatTicks();
            if(sig+1<end && tick>=sig[1].tick)tick=(++sig)->tick;
        }
    }
};
}
