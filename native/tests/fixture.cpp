// SPDX-License-Identifier: GPL-3.0-only
// Test DSO only. Not a musical instrument and not on the production allow list.
#include "ayplug.h"
#include <algorithm>
#include <new>
extern "C" AY_EXPORT const AyApi* ayaori_plugin(uint32_t version) {
    static const AyLane lanes[]={{"Fixture",0,0}};
    static const AyParam params[]={{1,0,0,0,1,1,"Dummy","Tests",nullptr}};
    static const AyApi api{
        1,sizeof(AyApi),"org.ayaori.fixture","Fixture",1,1,0,0,lanes,params,nullptr,
        [](uint32_t)->void*{return new(std::nothrow) int{};},
        [](void* p){delete static_cast<int*>(p);},[](void*){},
        [](void*,float* out,uint32_t n,const AyEvent*,uint32_t)->int32_t {
            std::fill_n(out,n*2,0.125f);return AY_OK;},
        [](const void*,uint32_t,uint32_t,float*)->int32_t{return AY_INVALID;},
        [](void*,uint32_t,uint32_t,float)->int32_t{return AY_INVALID;},
        [](void*,uint32_t,uint32_t)->int32_t{return AY_INVALID;},
        [](void*,const uint8_t*,uint32_t)->int32_t{return AY_INVALID;},
        [](const void*,uint8_t*,uint32_t)->uint32_t{return 0;},
        [](void*,const uint8_t*,uint32_t)->int32_t{return AY_INVALID;}};
    return version==1?&api:nullptr;
}
