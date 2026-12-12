/* SPDX-License-Identifier: GPL-3.0-only
 * Optional header-only checks for C11 or C++20 audio modules. */
#ifndef AYAORI_AYCHECK_V2_H
#define AYAORI_AYCHECK_V2_H
#include "ayplug_v2.h"
#include <math.h>
#include <stddef.h>

static inline int ay_value_v2(const AyParam* p,float v) {
    return p && isfinite(v) && p->minimum<=v && v<=p->maximum &&
           (!(p->flags&AY_DISCRETE) || truncf(v)==v);
}
static inline uint32_t ay_index_v2(const AyParam* pars,uint32_t count,uint32_t id) {
    uint32_t i;
    for(i=0;i<count;++i)if(pars[i].id==id)return i;
    return count;
}
/* Returns true when the host supplied distinct stereo buffers (or no input). */
static inline int ay_output_v2(const AyBlockV2* b) {
    if(!b || b->size!=sizeof(*b) || !b->output || !b->frames || b->frames>AY_MAX_BLOCK)return 0;
    if(b->input){
        uintptr_t in=(uintptr_t)b->input,out=(uintptr_t)b->output;
        if((in>out?in-out:out-in)<b->frames*2u*sizeof(float))return 0;
    }
    return 1;
}
static inline int32_t ay_silence_v2(const AyBlockV2* b,int32_t error) {
    if(ay_output_v2(b)){
        uint32_t i;for(i=0;i<2u*b->frames;++i)b->output[i]=0.0f;
    }
    return error;
}
/* Validate the whole sorted batch before mutating state. AY_WRITE is ABI 1 only.
 * Lane is a MIDI channel here, NOT a preset number or a hardware register. */
static inline int ay_validate_block_v2(const AyPluginV2* api,const AyBlockV2* b) {
    uint32_t i;
    if(!api || !ay_output_v2(b) || b->reserved || b->count>AY_MAX_EVENTS ||
       (b->count && !b->events) || ((b->input!=NULL)!=(api->role==AY_EFFECT_V2)) ||
       b->position>UINT64_MAX-b->frames)return 0;
    if(b->input)for(i=0;i<2u*b->frames;i++)if(!isfinite(b->input[i]))return 0;
    for(i=0;i<b->count;++i) {
        const AyEvent* e=b->events+i;
        if(e->reserved || e->frame>=b->frames || (i && e->frame<b->events[i-1].frame) ||
           !isfinite(e->value) || !isfinite(e->velocity) ||
           (e->kind!=AY_GLIDE && e->duration) || (e->kind!=AY_ON && e->velocity!=0))return 0;
        switch(e->kind) {
        case AY_ON: case AY_OFF: case AY_GLIDE:
            if(!(api->flags&AY_MIDI_V2) || !e->id || e->lane>=16 ||
               e->value<0 || e->value>127)return 0;
            if(e->kind==AY_ON && (e->velocity<=0 || e->velocity>1))return 0;
            if(e->kind==AY_GLIDE && (!(api->flags&AY_GLIDE_V2) || !e->duration))return 0;
            break;
        case AY_PARAMETER: {
            uint32_t idx=ay_index_v2(api->parameters,api->parameter_count,e->id);
            if(e->lane!=AY_GLOBAL || idx==api->parameter_count ||
               !(api->parameters[idx].flags&AY_AUTOMATE) ||
               !ay_value_v2(api->parameters+idx,e->value))return 0;
            break;
        }
        case AY_PANIC:
            if(e->lane!=AY_GLOBAL || e->id || e->value!=0)return 0;
            break;
        default:return 0;
        }
    }
    return 1;
}
#endif
