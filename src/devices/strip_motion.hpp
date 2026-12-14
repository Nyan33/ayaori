// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../../engine.hpp"
#include "native_fields.hpp"

namespace ayaori::devices {
inline ControlCursor stripCursor(const Plan& plan,int bus,Native field) noexcept {
    const auto key=stripKey(bus,field);
    for(const auto& lane:plan.motion[bus])if(lane.key==key)return {lane.values,plan.clock};
    return {};
}
struct PanCursor {
    ControlCursor curve;
    float left=1,right=1;
    PanCursor()=default;
    PanCursor(const Plan& plan,int bus,int balance):
        curve(stripCursor(plan,bus,Native::Pan)),
        left(std::min(1.f,(100-balance)/50.f)),right(std::min(1.f,balance/50.f)){}
    void advance(int frame) noexcept {
        if(!curve)return;
        const double pan=std::clamp(curve.at(frame)/ControlScale,0.,1.);
        left=float(std::min(1.,2.*(1.-pan)));
        right=float(std::min(1.,2.*pan));
    }
};
// Gain and pan follow post-insert audible time, even where an earlier
// Neptunia adds latency. The MIDI clock already wraps these offsets across
// loop boundaries. At unity and centre the legacy pass stays untouched.
inline void finishStrip(const Plan& plan,int bus,int position,int frames,float* audio,
                        const MidiBlock* clock=nullptr,int latency=0) noexcept {
    const auto& graph=plan.rack.routing;
    auto balance=graph.masterPan;int gain=plan.master;bool off=false;
    if(bus!=Master){
        const auto& sub=graph.groups[bus-FirstBus];
        balance=sub.pan;gain=sub.gain;off=sub.mute;
    }
    PanCursor pan(plan,bus,balance);
    auto volume=stripCursor(plan,bus,Native::Gain);
    auto mute=stripCursor(plan,bus,Native::Mute);
    if(!pan.curve && !volume && !mute && !off && gain==100 && balance==50)return;
    for(int i=0;i<frames;++i){
        const int time=clock?clock->position(latency,i):std::max(0,position+i-latency);
        pan.advance(time);
        const bool disabled=mute ? mute.at(time)>=ControlScale/2 : off;
        const auto level=disabled ? 0.f : volume ? float(volume.at(time)/ControlScale) : gain*.01f;
        audio[2*i]*=level*pan.left;
        audio[2*i+1]*=level*pan.right;
    }
}
}
