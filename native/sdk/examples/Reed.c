/* SPDX-License-Identifier: GPL-3.0-only
 * A small eight-voice reed instrument. No file or host services in process(). */
#include "aystate_v2.h"
#include <stdlib.h>

enum { Level=1001, Colour=1002, Voices=8, Tag=0x44454552 };
static const AyParam pars[]={
    {Level,0,AY_AUTOMATE,0,1,.72f,"Level","Output",NULL},
    {Colour,0,AY_AUTOMATE,0,1,.36f,"Third harmonic","Tone",NULL}
};
typedef struct Voice {
    uint32_t id,channel,remaining;
    double phase,key,target,step;
    float velocity,envelope;
    int released;
} Voice;
typedef struct Reed {
    Voice voices[Voices];
    uint32_t next;
    float values[2],attack,release;
    double rate;
} Reed;

static void* create(uint32_t rate) {
    Reed* r;
    if(rate<8000 || rate>192000)return NULL;
    r=(Reed*)calloc(1,sizeof(Reed));
    if(!r)return NULL;
    r->values[0]=pars[0].initial;r->values[1]=pars[1].initial;
    r->rate=rate;r->attack=1.f/(.004f*rate);r->release=1.f/(.024f*rate);
    return r;
}
static void reset(void* data) {
    Reed* r=(Reed*)data;
    memset(r->voices,0,sizeof(r->voices));r->next=0;
}
static int32_t get(const void* data,uint32_t id,float* value) {
    uint32_t index=ay_index_v2(pars,2,id);
    if(!data || !value || index==2)return AY_INVALID;
    *value=((const Reed*)data)->values[index];return AY_OK;
}
static int32_t set(void* data,uint32_t id,float value) {
    uint32_t index=ay_index_v2(pars,2,id);
    if(!data || index==2 || !ay_value_v2(pars+index,value))return AY_INVALID;
    ((Reed*)data)->values[index]=value;return AY_OK;
}
static uint32_t save(const void* data,uint8_t* out,uint32_t cap) {
    return data?ay_save_params_v2(Tag,pars,2,((const Reed*)data)->values,out,cap):0;
}
static int32_t load(void* data,const uint8_t* in,uint32_t n) {
    if(!data || ay_load_params_v2(Tag,pars,2,((Reed*)data)->values,in,n)!=AY_OK)return AY_INVALID;
    reset(data);return AY_OK;
}

static void event(Reed* r,const AyEvent* e) {
    uint32_t j;
    Voice* voice=NULL;
    if(e->kind==AY_PARAMETER){r->values[e->id==Level?0:1]=e->value;return;}
    if(e->kind==AY_PANIC){reset(r);return;}
    for(j=0;j<Voices;j++)if(r->voices[j].id==e->id && r->voices[j].channel==e->lane){
        voice=r->voices+j;break;
    }
    if(e->kind==AY_ON){
        /* Round-robin steal only when every voice is in use. */
        if(!voice){
            uint32_t index=r->next;
            for(j=0;j<Voices;j++){
                uint32_t candidate=(r->next+j)%Voices;
                if(!r->voices[candidate].id){index=candidate;break;}
            }
            voice=r->voices+index;r->next=(index+1)%Voices;
        }
        memset(voice,0,sizeof(*voice));
        voice->id=e->id;voice->channel=e->lane;voice->key=e->value;voice->velocity=e->velocity;
    } else if(voice && e->kind==AY_OFF)voice->released=1;
    else if(voice && !voice->released && e->kind==AY_GLIDE){
        voice->remaining=e->duration;voice->target=e->value;
        voice->step=(voice->target-voice->key)/e->duration;
    }
}
static float next(Reed* r) {
    static const double tau=6.283185307179586;
    uint32_t i;
    double sum=0;
    for(i=0;i<Voices;i++){
        Voice* v=r->voices+i;
        double freq,colour,angle;
        if(!v->id)continue;
        if(v->released){
            v->envelope-=r->release;
            if(v->envelope<=0){v->id=0;continue;}
        } else v->envelope=fminf(1,v->envelope+r->attack);
        freq=440.*exp2((v->key-69.)/12.)/r->rate;
        colour=freq<1./6.?r->values[1]:0;
        angle=v->phase*tau;
        if(freq<.5)sum+=(sin(angle)+colour*sin(3.*angle))/(1.+colour)*v->velocity*v->envelope;
        v->phase+=freq;v->phase-=floor(v->phase);
        if(v->remaining){
            v->key+=v->step;
            if(!--v->remaining)v->key=v->target;
        }
    }
    return (float)(sum*r->values[0]/Voices);
}
static int32_t process(void* data,const AyBlockV2* b) {
    Reed* r=(Reed*)data;uint32_t i,e=0;
    if(!r || !ay_validate_block_v2(ayaori_plugin_v2(AY_ABI_V2),b))return ay_silence_v2(b,AY_INVALID);
    for(i=0;i<b->frames;i++){
        while(e<b->count && b->events[e].frame==i)event(r,b->events+e++);
        b->output[2*i]=b->output[2*i+1]=next(r);
    }
    return AY_OK;
}
AY_V2_EXPORT const AyPluginV2* ayaori_plugin_v2(uint32_t abi) {
    static const AyPluginV2 plugin={
        AY_ABI_V2,sizeof(AyPluginV2),AY_INSTRUMENT_V2,AY_MIDI_V2|AY_GLIDE_V2,
        0,2,2,0,"org.ayaori.reed","Reed","Ayaori","1.0.0",pars,
        create,free,reset,process,get,set,save,load,NULL
    };
    return abi==AY_ABI_V2?&plugin:NULL;
}
