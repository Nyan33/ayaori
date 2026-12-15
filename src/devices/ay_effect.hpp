// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "external_effect.hpp"
#include "../../third_party/ayplug/host.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>
namespace ayaori::devices {
// One already-approved stereo processor per mixer slot. Never resolves a
// path and never opens a module; preparation is on a control thread.
class AyEffect final : public ExternalEffect {
    std::shared_ptr<const void> keepAlive;
    std::unique_ptr<sdk::Instance> effect;
    struct Voice {int track,id,pitch;uint32_t token;};
    std::array<Voice,AY_MAX_EVENTS> voices{};
    uint32_t count=0,next=1;
    int latency=0;
    std::array<AyEvent,AY_MAX_PARAMS> edits{};
    uint32_t numEdits{};
public:
    AyEffect(std::shared_ptr<const void> image,const sdk::Module& module,int rate,
             std::span<const uint8_t> state,int frames=0):keepAlive(std::move(image)),latency(frames){
        const auto& api=module.api();
        if(latency<0 || latency>rate || api.role!=AY_EFFECT_V2 || api.inputs!=2 || api.outputs!=2 || (api.flags&AY_MEDIA_V2))
            throw std::invalid_argument("Expected approved stereo effect without media");
        effect=std::make_unique<sdk::Instance>(module,rate);
        if(!state.empty() && !effect->load(state))throw std::invalid_argument("Effect state rejected");
    }
    int latencyFrames() const noexcept override {return latency;}
    void parameter(uint32_t id,float value) noexcept override {
        for(unsigned i=0;i<effect->api().parameter_count;++i){
            const auto& p=effect->api().parameters[i];
            if(p.id!=id || !(p.flags&AY_AUTOMATE) || !ay_value_v2(&p,value))continue;
            for(unsigned j=0;j<numEdits;++j)if(edits[j].id==id){edits[j].value=value;return;}
            if(numEdits<edits.size())edits[numEdits++]={0,AY_PARAMETER,AY_GLOBAL,id,0,value,0,0};
            return;
        }
    }
    void reset() noexcept override {count=0;next=1;effect->reset();}
    bool process(uint64_t position,int frames,const float* input,float* output,
                 std::span<const MidiEvent> midi={},int first=0) noexcept override {
        if(frames<1 || frames>AY_MAX_BLOCK || !input || !output || input==output || first<0)return false;
        std::array<AyEvent,AY_MAX_EVENTS> events{};
        const auto editCount=numEdits;
        auto used=editCount;
        std::copy_n(edits.begin(),numEdits,events.begin());
        numEdits=0;
        bool overflow=false;
        if(effect->api().flags&AY_MIDI_V2)for(const auto& item:midi){
            if(item.offset<first || item.offset-first>=frames)continue;
            if(used==AY_MAX_EVENTS){overflow=true;break;}
            const auto time=uint32_t(item.offset-first);
            if(item.kind==MidiKind::Panic){count=0;events[used++]={time,AY_PANIC,AY_GLOBAL,0,0,0,0,0};continue;}
            if(item.track<0 || item.id<=0 || item.pitch<0 || item.pitch>127)continue;
            auto at=std::find_if(voices.begin(),voices.begin()+count,
                  [&](const auto& v){return v.track==item.track && v.id==item.id;});
            if(item.kind==MidiKind::NoteOff){
                if(at==voices.begin()+count)continue;
                events[used++]={time,AY_OFF,0,at->token,0,float(at->pitch),0,0};
                *at=voices[--count];
            }else if(at==voices.begin()+count){
                if(count==voices.size() || !next){overflow=true;break;}
                const auto token=next++;
                voices[count++]={item.track,item.id,item.pitch,token};
                events[used++]={time,AY_ON,0,token,0,float(item.pitch),
                    float(std::clamp(item.velocity,1,127))/127.f,0};
            }
        }
        // There is no unbounded growth or dropped release on overflow.
        if(overflow){
            count=0;next=1;events[0]={0,AY_PANIC,AY_GLOBAL,0,0,0,0,0};used=1;
            // Keep the accepted edits even when an extreme MIDI packet
            // has to release all held notes rather than dropping a note-off.
            while(used<=editCount){events[used]=edits[used-1];++used;}
        }
        const AyBlockV2 block{sizeof(AyBlockV2),uint32_t(frames),position,input,output,events.data(),used,0};
        return effect->process(block)==AY_OK;
    }
};
}
