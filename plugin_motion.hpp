// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"

namespace ayaori {
// Render caches depend on the clock and this plug-in's own control stream,
// not the presence of a tempo envelope or an unrelated neighbouring rack.
inline bool samePluginControls(const Song& a,const Song& b,int track,DeviceKind role) noexcept{
    const auto relevant=[&](const Automation& c){
        const auto& k=c.target.key;
        if(c.target==Tempo)return true;
        // The printed insert is downstream of its track generator, pan
        // and gain, but upstream of local effects and of Master. Dragging
        // another strip must not silence an otherwise valid printed stem.
        const bool print=role==DeviceKind::VstInsert;
        if(!bound(c.target))return print && c.target.owner==track+1;
        if(k.orphan || k.bus()!=track)return false;
        return k.device==role || (print && (k.device==DeviceKind::Strip || k.device==DeviceKind::SoundFont));
    };
    auto i=a.automation.begin(),j=b.automation.begin();
    for(;;){
        i=std::find_if(i,a.automation.end(),relevant);
        j=std::find_if(j,b.automation.end(),relevant);
        if(i==a.automation.end() || j==b.automation.end())
            return i==a.automation.end() && j==b.automation.end();
        if(*i!=*j)return false;
        ++i;++j;
    }
}
// Worker side only. Emit each exact knot plus intermediate values along
// non-flat ramps. A silent 2048-bar hold costs one event, not gigabytes.
// AYPLUG has instantaneous parameter events; ~1 ms interpolation keeps
// automation independent from the caller's block size. VST3 receives the
// same clock-mapped points in per-parameter queues. From time zero until
// the first clip begins, the actual instrument preset is left untouched.
template<class Point>
void pluginControlPoints(const Song& song,int track,DeviceKind role,const ClockMap& clock,Point point){
    const int stride=std::max(1,clock.rate/1000);
    const int end=clock.frame(clock.endTick);
    for(const auto& part:song.automation){
        const auto& k=part.target.key;
        if(!bound(part.target) || k.orphan || k.bus()!=track || k.device!=role ||
           song.find(part.target)!=&part)continue;
        int first=part.first;
        for(const auto& item:song.automation)
            if(item.target==part.target)first=std::min(first,item.first);
        auto envelope=song.envelope(part.target);
        MotionMap map{std::move(envelope->keys)};
        ControlCursor cursor(map,clock);
        bool hasPrevious=false;
        double previous=0;
        const auto emitValue=[&](int frame,bool exact){
            const auto v=part.info.native(cursor.at(frame));
            if(!hasPrevious || v!=previous)point(k,part.info,frame,v,exact);
            previous=v;hasPrevious=true;
        };
        for(size_t i=0;i<map.keys.size();++i){
            const auto& a=map.keys[i];
            if(a.tick<first)continue;
            const auto* b=i+1<map.keys.size()?&map.keys[i+1]:nullptr;
            if(b && b->tick==a.tick)continue; // right-hand clip wins at a join
            const auto start=clock.frame(a.tick);
            if(start>=end)break;
            emitValue(start,true);
            if(!b || a.hold || b->value==a.value)continue;
            const int limit=std::min(clock.frame(b->tick),end);
            for(int f=start+stride;f<limit;f+=stride)emitValue(f,false);
        }
    }
}
}
