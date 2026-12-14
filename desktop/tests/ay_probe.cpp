// SPDX-License-Identifier: GPL-3.0-only
// Test-only, deterministic square-wave instrument. It is not a Studio device.
#define AY_BUILD_V2
#include "ayplug_v2.h"
#include "ayeditor.h"
#include <cmath>
#include <cstring>
#include <new>
struct Voice {
    uint32_t rate,id=0,phase=0,step=0;
    float level=0.25f,shape=0.5f;
};
static void* create(uint32_t rate){return new(std::nothrow) Voice{rate};}
static void destroy(void* p){delete static_cast<Voice*>(p);}
static void reset(void* p){auto& v=*static_cast<Voice*>(p);v.phase=v.id=v.step=0;v.shape=0.5f;}
static int32_t process(void* p,const AyBlockV2* b){
    auto& v=*static_cast<Voice*>(p);uint32_t j=0;
    for(uint32_t f=0;f<b->frames;++f){
        while(j<b->count && b->events[j].frame==f){
            const auto& e=b->events[j++];
            if(e.kind==AY_OFF && v.id==e.id)v.id=0;
            if(e.kind==AY_ON && e.value>=12 && e.value<=17)v.shape=(e.value-11)/8;
            else if(e.kind==AY_ON || (e.kind==AY_GLIDE && e.id==v.id)){
                v.step=uint32_t(440*std::exp2((e.value-69)/12)*65536/v.rate);
                v.id=e.id;
            }
        }
        v.phase=(v.phase+v.step)&65535u;
        b->output[2*f]=b->output[2*f+1]=v.id?(v.phase>=32768?1.f:-1.f)*v.level*v.shape:0.f;
    }
    return AY_OK;
}
static int32_t get(const void* p,uint32_t id,float* dst){
    if(id!=7001)return AY_INVALID;*dst=static_cast<const Voice*>(p)->level;return AY_OK;
}
static int32_t set(void* p,uint32_t id,float v){
    if(id!=7001 || !(v>=0 && v<=1))return AY_INVALID;static_cast<Voice*>(p)->level=v;return AY_OK;
}
static uint32_t save(const void* p,uint8_t* d,uint32_t size){
    if(!d)return 4;if(size<4)return 0;std::memcpy(d,&static_cast<const Voice*>(p)->level,4);return 4;
}
static int32_t load(void* p,const uint8_t* d,uint32_t n){
    if(n!=4)return AY_INVALID;float v;std::memcpy(&v,d,4);return set(p,7001,v);
}
extern "C" AY_V2_EXPORT const AyKeysV1* ayaori_keys_v1(uint32_t abi){
    static constexpr AyKeysV1 keys{1,sizeof(AyKeysV1),12,17};return abi==1?&keys:nullptr;
}
extern "C" AY_V2_EXPORT const AyPluginV2* ayaori_plugin_v2(uint32_t abi){
    static constexpr AyParam level{7001,0,AY_AUTOMATE,0,1,.25f,"Level","Pulse",nullptr};
    static constexpr AyPluginV2 api{2,sizeof(AyPluginV2),AY_INSTRUMENT_V2,AY_MIDI_V2|AY_GLIDE_V2,
        0,2,1,0,"org.ayaori.probe","Probe","Ayaori","1.0.0",&level,
        create,destroy,reset,process,get,set,save,load,nullptr};
    return abi==2?&api:nullptr;
}
