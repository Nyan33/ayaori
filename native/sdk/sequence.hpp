// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "host.hpp"
#include <algorithm>
#include <array>
#include <deque>
#include <map>
#include <stdexcept>
#include <utility>
namespace ayaori::sdk {
using Events=std::vector<AyEvent>;
inline AyEvent automate(uint32_t frame,uint32_t id,float value) {
    return {frame,AY_PARAMETER,AY_GLOBAL,id,0,value,0,0};
}
inline AyEvent panic(uint32_t frame) {
    return {frame,AY_PANIC,AY_GLOBAL,0,0,0,0,0};
}

// Worker-side MIDI 1.0 note translator for a chronological stream of complete
// three-byte messages. Overlaps on one key are paired FIFO, not by key alone.
// Other MIDI messages need an explicit author mapping; never reinterpret as notes.
class Notes {
    std::map<unsigned,std::deque<std::pair<uint32_t,uint32_t>>> pending;
    uint32_t next=1,last=0;
public:
    Events events;
    uint32_t midi(uint32_t frame,uint8_t status,uint8_t key,uint8_t velocity) {
        const auto cmd=status&0xf0;
        const uint32_t channel=status&15;
        if((cmd!=0x80 && cmd!=0x90) || key>=128 || velocity>=128 || frame<last)
            throw std::invalid_argument("expected chronological MIDI note-on/off");
        last=frame;
        const auto k=channel*128+key;
        if(cmd==0x90 && velocity){
            if(!next)throw std::overflow_error("placement IDs exhausted");
            auto id=next++;
            pending[k].emplace_back(id,frame);
            events.push_back({frame,AY_ON,channel,id,0,float(key),float(velocity)/127.f,0});
            return id;
        }
        auto it=pending.find(k);
        if(it==pending.end())return 0;
        auto [id,onset]=it->second.front();
        if(frame==onset)throw std::invalid_argument("zero-length MIDI gate");
        it->second.pop_front();
        if(it->second.empty())pending.erase(it);
        events.push_back({frame,AY_OFF,channel,id,0,float(key),0,0});
        return id;
    }
    void glide(uint32_t frame,uint32_t channel,uint32_t id,float target,uint32_t frames) {
        events.push_back({frame,AY_GLIDE,channel,id,frames,target,0,0});
    }
};

// Compile on a worker; no allocation or search in pull(). The density limit is
// independent of host partition so that changing an audio buffer cannot break it.
class Schedule {
    Events timeline;
    size_t cursor=0;
    std::array<AyEvent,AY_MAX_EVENTS> batch{};
public:
    Schedule(const AyPluginV2& api,Events events):timeline(std::move(events)) {
        auto order=[](uint32_t k){
            switch(k){
            case AY_PANIC:return 0;
            case AY_OFF:return 1;
            case AY_PARAMETER:return 2;
            case AY_ON:return 3;
            default:return 4;
            }
        };
        std::stable_sort(timeline.begin(),timeline.end(),[&](const auto& a,const auto& b){
            return std::pair{a.frame,order(a.kind)}<std::pair{b.frame,order(b.kind)};
        });
        float in[2]{},out[2]{};
        for(size_t i=0;i<timeline.size();++i) {
            auto e=timeline[i];
            if(i>=AY_MAX_EVENTS && e.frame-timeline[i-AY_MAX_EVENTS].frame<AY_MAX_BLOCK)
                throw std::invalid_argument("more than 256 events in a 256-frame window");
            e.frame=0;
            AyBlockV2 b{sizeof(b),1,0,api.inputs?in:nullptr,out,&e,1,0};
            if(!ay_validate_block_v2(&api,&b))throw std::invalid_argument("event incompatible with module");
        }
    }
    void rewind() noexcept {cursor=0;}
    void pull(AyBlockV2& block) noexcept {
        block.count=0;block.events=batch.data();
        while(cursor<timeline.size() && timeline[cursor].frame<block.position+block.frames &&
              block.count<AY_MAX_EVENTS){
            auto& e=batch[block.count++];e=timeline[cursor++];
            e.frame-=static_cast<uint32_t>(block.position);
        }
    }
};

// The caller keeps both instances alive, and controls their state only while
// stopped. A failed block silences the chain until explicit off-thread recovery.
class Chain {
    Instance &instrument,&effect;
    Schedule notes,controls;
    uint64_t position=0;
    float bus[2*AY_MAX_BLOCK]{};
    bool failed=false;
public:
    Chain(Instance& source,Instance& insert,Events a={},Events b={}):
        instrument(source),effect(insert),notes(source.api(),std::move(a)),controls(insert.api(),std::move(b)) {
        if(source.sample_rate!=insert.sample_rate)throw std::invalid_argument("sample rates must match");
        if(source.api().role!=AY_INSTRUMENT_V2 || insert.api().role!=AY_EFFECT_V2)
            throw std::invalid_argument("select an instrument then an effect");
    }
    void restart() noexcept {
        instrument.reset();effect.reset();notes.rewind();controls.rewind();position=0;failed=false;
    }
    int32_t render(float* out,uint32_t frames) noexcept {
        AyBlockV2 b{sizeof(b),frames,position,nullptr,out,nullptr,0,0};
        if(failed || !out || !frames || frames>AY_MAX_BLOCK || position>UINT64_MAX-frames)
            return ay_silence_v2(&b,AY_INVALID);
        b.output=bus;notes.pull(b);
        auto result=instrument.process(b);
        b.input=bus;b.output=out;
        if(result==AY_OK){controls.pull(b);result=effect.process(b);}
        if(result!=AY_OK){failed=true;return ay_silence_v2(&b,result);}
        position+=frames;
        return AY_OK;
    }
};
}
