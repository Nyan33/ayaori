// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "module.hpp"
#include <tuple>

namespace ay {
// Build off-thread. The song is never allowed to choose a module or pin.
// Lane indices are zero-based; MIDI channels 1..lane_count map to these lanes.
class Score {
    uint32_t next=1;
    std::vector<AyEvent> events;
public:
    uint32_t note(uint32_t lane,float midi,float velocity,uint32_t first,uint32_t end) {
        check(first<end && next!=0,"invalid gate");
        const auto id=next++;
        events.push_back({first,AY_ON,lane,id,0,midi,velocity,0});
        events.push_back({end,AY_OFF,lane,id,0,0,0,0});
        return id;
    }
    void glide(uint32_t lane,uint32_t id,float midi,uint32_t first,uint32_t end) {
        check(id && first<end,"empty glide");
        events.push_back({first,AY_GLIDE,lane,id,end-first,midi,0,0});
    }
    void automate(uint32_t lane,uint32_t parameter,float value,uint32_t frame) {
        events.push_back({frame,AY_PARAMETER,lane,parameter,0,value,0,0});
    }
    std::vector<AyEvent> finish() && {
        auto key=[](const AyEvent& e) {
            unsigned order=e.kind==AY_OFF?0:e.kind==AY_PARAMETER?1:e.kind==AY_ON?2:3;
            return std::pair{e.frame,order};
        };
        std::stable_sort(events.begin(),events.end(),[&](const auto& a,const auto& b){return key(a)<key(b);});
        for(size_t i=AY_MAX_EVENTS;i<events.size();++i)
            check(events[i-AY_MAX_EVENTS].frame!=events[i].frame,"event density exceeds ABI");
        return std::move(events);
    }
};
class NativeSource {
    Instance device;
    const std::vector<AyEvent> score;
    uint32_t position=0;
    size_t cursor=0;
public:
    NativeSource(const Module& m,uint32_t rate,Score source,std::span<const uint8_t> state={}):
        device(m,rate),score(std::move(source).finish()) {
        if(!state.empty()) check(state.size()<=AY_MAX_STATE &&
            device.api.load(device.data,state.data(),uint32_t(state.size()))==AY_OK,"invalid instrument state");
        for(auto& e:score) check(e.lane<device.api.lane_count ||
            (e.lane==AY_GLOBAL && e.kind==AY_PARAMETER),"no such hardware channel");
    }
    // All automation lanes must carry a value at frame zero for looping.
    void restart() noexcept {device.api.reset(device.data);position=0;cursor=0;}
    uint32_t frame() const noexcept {return position;}
    int32_t render(float* stereo,uint32_t frames) noexcept {
        if(!stereo || !frames || frames>AY_MAX_BLOCK || position>UINT32_MAX-frames) return AY_INVALID;
        uint32_t rendered=0;
        while(rendered<frames) {
            auto stop=position+frames-rendered;
            size_t end=cursor;
            while(end<score.size() && score[end].frame<stop && end-cursor<AY_MAX_EVENTS) ++end;
            if(end<score.size() && score[end].frame<stop) {
                stop=score[end].frame;
                while(end>cursor && score[end-1].frame==stop) --end;
            }
            AyEvent block[AY_MAX_EVENTS];
            uint32_t count=0;
            while(cursor<end) {
                block[count]=score[cursor++];
                block[count++].frame-=position;
            }
            auto n=stop-position;
            int32_t rc=device.api.render(device.data,stereo+2*rendered,n,block,count);
            if(rc!=AY_OK) {std::fill_n(stereo,2*frames,0.f);restart();return rc;}
            rendered+=n;position=stop;
        }
        return AY_OK;
    }
};
}
