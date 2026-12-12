// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "host.hpp"
#include "aystate_v2.h"
#include "../host/module.hpp"
namespace ayaori::sdk {
// An opaque patch, not a loader. Never put executable paths or trust pins here.
struct Patch {std::string id,bank;State state;};
struct Pair {Patch source,insert;};
inline State encode(const Pair& pair) {
    State out{'A','Y','P','2',1,0,0,0};
    for(auto* p:{&pair.source,&pair.insert}){
        ay::check(!p->id.empty() && p->id.size()<=127 && (p->bank.empty()||p->bank.size()==64) &&
                  !p->state.empty() && p->state.size()<=AY_MAX_STATE,"invalid patch size");
        out.push_back(uint8_t(p->id.size()));out.push_back(uint8_t(p->bank.size()));
        uint8_t bytes[4];ay_put32_v2(bytes,uint32_t(p->state.size()));
        out.insert(out.end(),bytes,bytes+4);
        out.insert(out.end(),p->id.begin(),p->id.end());
        out.insert(out.end(),p->bank.begin(),p->bank.end());
        out.insert(out.end(),p->state.begin(),p->state.end());
    }
    const auto sum=ay::digest(out);
    out.insert(out.end(),sum.begin(),sum.end());
    return out;
}
inline Pair decode(std::span<const uint8_t> in) {
    ay::check(in.size()>=72 && in.size()<=AY_MAX_STATE*2+512 &&
              !memcmp(in.data(),"AYP2",4) && ay_get32_v2(in.data()+4)==1,"unknown pair patch");
    auto data=in.first(in.size()-64);
    auto hash=ay::digest(data);
    ay::check(std::equal(hash.begin(),hash.end(),in.end()-64),"damaged pair patch");
    data=data.subspan(8);
    auto take=[&](size_t n){
        ay::check(n<=data.size(),"truncated pair patch");
        auto span=data.first(n);data=data.subspan(n);return span;
    };
    Pair pair;
    for(auto* p:{&pair.source,&pair.insert}){
        auto h=take(6);auto count=ay_get32_v2(h.data()+2);
        ay::check(h[0] && h[0]<=127 && (!h[1]||h[1]==64) &&
                  count && count<=AY_MAX_STATE,"out-of-range patch");
        auto id=take(h[0]),bank=take(h[1]),state=take(count);
        p->id.assign(id.begin(),id.end());p->bank.assign(bank.begin(),bank.end());
        p->state.assign(state.begin(),state.end());
    }
    ay::check(data.empty(),"trailing pair data");
    return pair;
}
}
