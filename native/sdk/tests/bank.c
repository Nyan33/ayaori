/* SPDX-License-Identifier: GPL-3.0-only
 * Test-only bank reader; a new binding must precede load. No borrowed path. */
#include "aystate_v2.h"
#include <stdlib.h>
typedef struct Sampler {const uint8_t* pcm;uint8_t key[32];} Sampler;
static void* create(uint32_t rate){return rate>=8000&&rate<=192000?calloc(1,sizeof(Sampler)):NULL;}
static void reset(void* p){(void)p;}
static int32_t bind_bank(void* p,const AyMediaV2* bank){
    Sampler* s=(Sampler*)p;
    if(!bank){memset(s,0,sizeof(*s));return AY_OK;}
    if(bank->size!=sizeof(*bank)||bank->reserved||!bank->data||bank->bytes<4||
       bank->bytes>AY_MAX_MEDIA_V2||memcmp(bank->data,"PCM",3))return AY_INVALID;
    s->pcm=bank->data+3;memcpy(s->key,bank->sha256,32);return AY_OK;
}
static uint32_t save(const void* p,uint8_t* out,uint32_t cap){
    if(!out)return 32;
    if(cap<32)return 0;
    memcpy(out,((const Sampler*)p)->key,32);return 32;
}
static int32_t load(void* p,const uint8_t* in,uint32_t bytes){
    return in&&bytes==32&&!memcmp(((Sampler*)p)->key,in,32)?AY_OK:AY_INVALID;
}
static int32_t get(const void* p,uint32_t id,float* v){(void)p;(void)id;(void)v;return AY_INVALID;}
static int32_t set(void* p,uint32_t id,float v){(void)p;(void)id;(void)v;return AY_INVALID;}
static int32_t process(void* p,const AyBlockV2* b){
    const Sampler* s=(const Sampler*)p;uint32_t i;
    if(!ay_validate_block_v2(ayaori_plugin_v2(2),b))return ay_silence_v2(b,AY_INVALID);
    for(i=0;i<2*b->frames;i++)b->output[i]=s->pcm?s->pcm[0]/256.f:0;
    return AY_OK;
}
AY_V2_EXPORT const AyPluginV2* ayaori_plugin_v2(uint32_t abi) {
    static const AyPluginV2 plugin={
        2,sizeof(AyPluginV2),AY_INSTRUMENT_V2,AY_MEDIA_V2,0,2,0,0,
        "org.ayaori.bank","Bank","Ayaori","1.0.0",NULL,
        create,free,reset,process,get,set,save,load,bind_bank
    };
    return abi==2?&plugin:NULL;
}
