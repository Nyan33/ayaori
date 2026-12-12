// SPDX-License-Identifier: GPL-3.0-only
// A true two-input effect: left/right trim and reversible polarity.
#include "aystate_v2.h"
#include <new>
namespace {
constexpr uint32_t tag=0x4d495254;
constexpr AyParam params[]={
    {3001,0,AY_AUTOMATE,0,2,1,"Left","Trim",nullptr},
    {3002,0,AY_AUTOMATE,0,2,1,"Right","Trim",nullptr},
    {3003,0,AY_AUTOMATE|AY_DISCRETE,0,1,0,"Polarity","Trim","Normal|Invert"}
};
struct Trim {float value[3]{1,1,0};};
void* create(uint32_t rate){return rate>=8000 && rate<=192000 ? new(std::nothrow) Trim : nullptr;}
void destroy(void* t){delete static_cast<Trim*>(t);}
void reset(void*){} // Stateless DSP; transport reset must not clear controls.
int32_t get(const void* data,uint32_t id,float* value) {
    auto index=ay_index_v2(params,3,id);
    if(!data || !value || index==3)return AY_INVALID;
    *value=static_cast<const Trim*>(data)->value[index];return AY_OK;
}
int32_t set(void* data,uint32_t id,float value) {
    auto index=ay_index_v2(params,3,id);
    if(!data || index==3 || !ay_value_v2(params+index,value))return AY_INVALID;
    static_cast<Trim*>(data)->value[index]=value;return AY_OK;
}
uint32_t save(const void* data,uint8_t* out,uint32_t cap) {
    return data?ay_save_params_v2(tag,params,3,static_cast<const Trim*>(data)->value,out,cap):0;
}
int32_t load(void* data,const uint8_t* in,uint32_t n) {
    return data?ay_load_params_v2(tag,params,3,static_cast<Trim*>(data)->value,in,n):AY_INVALID;
}
int32_t process(void* data,const AyBlockV2* b) {
    if(!data || !ay_validate_block_v2(ayaori_plugin_v2(AY_ABI_V2),b))return ay_silence_v2(b,AY_INVALID);
    auto& p=static_cast<Trim*>(data)->value;
    uint32_t e=0;
    for(uint32_t i=0;i<b->frames;++i){
        while(e<b->count && b->events[e].frame==i){
            const auto& event=b->events[e++];
            if(event.kind==AY_PARAMETER)p[ay_index_v2(params,3,event.id)]=event.value;
        }
        const float sign=p[2]?-1.f:1.f;
        for(uint32_t side=0;side<2;++side){
            const auto index=i*2+side;
            b->output[index]=b->input[index]*p[side]*sign;
        }
    }
    return AY_OK;
}
}
extern "C" AY_V2_EXPORT const AyPluginV2* ayaori_plugin_v2(uint32_t abi) {
    static constexpr AyPluginV2 plugin={
        AY_ABI_V2,sizeof(AyPluginV2),AY_EFFECT_V2,0,2,2,3,0,
        "org.ayaori.trim","Trim","Ayaori","1.0.0",params,
        create,destroy,reset,process,get,set,save,load,nullptr
    };
    return abi==AY_ABI_V2?&plugin:nullptr;
}
