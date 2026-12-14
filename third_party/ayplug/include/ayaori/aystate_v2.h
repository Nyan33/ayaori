/* SPDX-License-Identifier: GPL-3.0-only
 * Optional portable offline state for simple parameter-only modules.
 * Canonical little-endian: plugin tag, schema, count, {stable id, IEEE binary32}.
 * A module with media or a more complex patch should define its own schema. */
#ifndef AYAORI_AYSTATE_V2_H
#define AYAORI_AYSTATE_V2_H
#include "aycheck_v2.h"
#include <string.h>
static inline void ay_put32_v2(uint8_t* p,uint32_t v) {
    unsigned i;for(i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8u));
}
static inline uint32_t ay_get32_v2(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static inline uint32_t ay_save_params_v2(uint32_t tag,const AyParam* pars,uint32_t n,
                                         const float* values,uint8_t* out,uint32_t cap) {
    uint32_t i,size=12u+n*8u;
    if(n>AY_MAX_PARAMS || (n && (!pars||!values)))return 0;
    if(!out)return cap==0?size:0;
    if(cap<size)return 0;
    ay_put32_v2(out,tag);ay_put32_v2(out+4,1);ay_put32_v2(out+8,n);
    for(i=0;i<n;++i){
        uint32_t bits;memcpy(&bits,values+i,4);
        ay_put32_v2(out+12+i*8,pars[i].id);ay_put32_v2(out+16+i*8,bits);
    }
    return size;
}
static inline int32_t ay_load_params_v2(uint32_t tag,const AyParam* pars,uint32_t n,
                                         float* values,const uint8_t* in,uint32_t bytes) {
    float next[AY_MAX_PARAMS];uint8_t seen[AY_MAX_PARAMS]={0};uint32_t i;
    if(!in || n>AY_MAX_PARAMS || (n && (!pars||!values)) || bytes!=12u+n*8u ||
       ay_get32_v2(in)!=tag || ay_get32_v2(in+4)!=1 || ay_get32_v2(in+8)!=n)return AY_INVALID;
    for(i=0;i<n;++i){
        uint32_t idx=ay_index_v2(pars,n,ay_get32_v2(in+12+i*8)),bits=ay_get32_v2(in+16+i*8);
        if(idx==n || seen[idx])return AY_INVALID;
        seen[idx]=1;memcpy(next+idx,&bits,4);
        if(!ay_value_v2(pars+idx,next[idx]))return AY_INVALID;
    }
    if(n)memcpy(values,next,n*sizeof(float));
    return AY_OK;
}
#endif
