// SPDX-License-Identifier: GPL-3.0-only
// Optional C++20 authoring helper. Nothing here crosses the C boundary.
#pragma once
#include "ayplug.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <new>
#include <span>

namespace aychip {
using U=uint32_t;
using Byte=uint8_t;
constexpr U discrete=AY_DISCRETE, automation=AY_AUTOMATE, knob=discrete|automation;
constexpr U level=1, region=2, length=120, speed=121, loop=122;
constexpr U arp=128, volume=144, color=160, steps=16;
constexpr U maxBytes=65536;

template<U lanes,U colors,int timbreMax,U pitched=lanes,U levels=lanes,size_t N=0>
constexpr auto controls(std::array<AyParam,N> source,const char* timbre) {
    std::array<AyParam,N+5+3*steps> p{};
    size_t i=0;
    p[i++]={level,0,automation,0,1,0.78f,"Output","Master",nullptr};
    p[i++]={region,0,discrete,0,1,0,"Clock","Master","NTSC|PAL"};
    for (auto v:source) p[i++]=v;
    p[i++]={length,lanes,knob,0,16,0,"Steps","Sequence",nullptr};
    p[i++]={speed,lanes,knob,1,120,12,"Steps / s","Sequence",nullptr};
    p[i++]={loop,lanes,knob,0,16,1,"Loop from","Sequence",nullptr};
    for (U j=0;j<steps;j++) {
        p[i++]={arp+j,pitched,knob|AY_MACRO,-36,36,0,"Pitch","Sequence",nullptr};
        p[i++]={volume+j,levels,knob|AY_MACRO,0,15,15,"Level","Sequence",nullptr};
        p[i++]={color+j,colors,knob|AY_MACRO,-1,timbreMax,-1,timbre,"Sequence",nullptr};
    }
    return p;
}

struct Settings {
    float data[AY_MAX_LANES+1][AY_MAX_PARAMS]{};
    Byte bytes[maxBytes]{};
    U count{};
    float& at(U lane,U id) {return data[lane==AY_GLOBAL ? AY_MAX_LANES : lane][id];}
    float at(U lane,U id) const {return data[lane==AY_GLOBAL ? AY_MAX_LANES : lane][id];}
    int integer(U lane,U id) const {return int(at(lane,id));}
    bool pal() const {return at(AY_GLOBAL,region)!=0;}
    void sequence(U lane,std::initializer_list<int> notes,U hz) {
        at(lane,length)=float(notes.size());at(lane,speed)=float(hz);
        U n=0;
        for(int x:notes) at(lane,arp+n++)=float(x);
    }
};
struct Voice {
    U id{},remaining{},phase{},index{};
    double pitch{},target{},delta{};
    float velocity{};
    bool changed{},attack{};
    double note(const Settings& s,U lane) const {
        return pitch+(s.at(lane,length)>0 ? s.at(lane,arp+index) : 0);
    }
    float amplitude(const Settings& s,U lane) const {
        return velocity*(s.at(lane,length)>0 ? s.at(lane,volume+index)/15.f : 1.f);
    }
    int timbre(const Settings& s,U lane,int fallback) const {
        int value=s.integer(lane,color+index);
        return (value<0 || s.at(lane,length)==0) ? fallback : value;
    }
    void advance(const Settings& s,U lane,U rate) {
        if(remaining) {
            --remaining;
            pitch=remaining?pitch+delta:target;
            changed=true;
        }
        U size=U(s.integer(lane,length));
        if(size && (phase+=U(s.integer(lane,speed)))>=rate) {
            phase-=rate;
            auto next=index+1, start=U(s.integer(lane,loop));
            if(next>=size) next=start && start<=size ? start-1 : size-1;
            if(index!=next) { index=next;changed=true; }
        }
    }
};
inline double hz(double note) {return 440.0*std::exp2((note-69.0)/12.0);}
inline U hash(std::span<const Byte> input) {
    U value=2166136261u;
    for(Byte b:input) value=(value^b)*16777619u;
    return value;
}
inline void put(Byte*& p,U value) {
    for(int i=0;i<4;i++) *p++=Byte(value>>(8*i));
}
inline U take(const Byte*& p) {
    U n=0;
    for(int i=0;i<4;i++) n|=U(*p++)<<(8*i);
    return n;
}
inline bool permitted(const AyParam& p,U lane) {
    return p.lanes ? lane<AY_MAX_LANES && (p.lanes&(1u<<lane)) : lane==AY_GLOBAL;
}
inline bool valid(const AyParam& p,float value) {
    return value>=p.minimum && value<=p.maximum &&
           (!(p.flags&discrete) || value==std::trunc(value));
}

template<class Chip>
class Device {
    static constexpr U n=U(Chip::lanes.size());
    static_assert(n>0 && n<=AY_MAX_LANES && Chip::maxSample<=maxBytes);
    static_assert([] {
        for(auto& p:Chip::params) if(!p.id || p.id>=AY_MAX_PARAMS || (p.lanes>>n)) return false;
        return Chip::params.size()<=AY_MAX_PARAMS;
    }());
    static constexpr auto lookup=[] {
        std::array<const AyParam*,AY_MAX_PARAMS> t{};
        for(auto& p:Chip::params) t[p.id]=&p;
        return t;
    }();
    Chip engine{};
    U rate;
    Settings s{};
    Voice v[n]{};
    static Device& self(void* p){return *static_cast<Device*>(p);}
    static const Device& self(const void* p){return *static_cast<const Device*>(p);}
    template<class F> static void each(F f) {
        for(auto& p:Chip::params) {
            if(!p.lanes) f(p,AY_GLOBAL);
            else for (U i=0;i<n;++i) if(p.lanes&(1u<<i)) f(p,i);
        }
    }
    static bool known(U lane,U id) {
        return id<AY_MAX_PARAMS && lookup[id] && permitted(*lookup[id],lane);
    }
    void reset() {
        for(auto& a:v) a={};
        engine.reset(s,rate);
    }
    explicit Device(U sr):rate(sr) {
        each([&](auto& p,U lane){s.at(lane,p.id)=p.initial;});
        Chip::factory(s);
        reset();
    }
    bool eventValid(const AyEvent& e) const {
        if(e.reserved || !std::isfinite(e.value) || !std::isfinite(e.velocity)) return false;
        switch(e.kind) {
        case AY_ON: return e.lane<n && e.id && e.value>=0 && e.value<=127 &&
                          e.velocity>0 && e.velocity<=1;
        case AY_OFF: return e.lane<n && e.id;
        case AY_GLIDE: return e.lane<n && e.id && e.duration && e.value>=0 && e.value<=127 &&
                              (Chip::lanes[e.lane].flags&AY_PITCH) && Chip::glide(e.lane,s);
        case AY_PARAMETER: return known(e.lane,e.id) && (lookup[e.id]->flags&automation) &&
                                  valid(*lookup[e.id],e.value);
        case AY_WRITE: return e.lane==AY_GLOBAL && Chip::accepts(e.id) && e.value>=0 &&
                              e.value<=255 && std::trunc(e.value)==e.value;
        case AY_PANIC: return e.lane==AY_GLOBAL;
        default: return false;
        }
    }
    void event(const AyEvent& e) {
        U i=e.lane;
        if(e.kind==AY_PANIC) {reset();return;}
        if(e.kind==AY_WRITE) {engine.write(e.id,Byte(e.value));return;}
        if(e.kind==AY_PARAMETER) {
            s.at(i,e.id)=e.value;
            if(i!=AY_GLOBAL) {
                if(e.id==length && v[i].index>=U(e.value)) v[i].index=0;
                v[i].changed=true;
            }
            return;
        }
        auto& a=v[i];
        if(e.kind==AY_ON) {
            if(a.id) engine.stop(i,s);
            a={};a.id=e.id;a.velocity=e.velocity;a.pitch=e.value;
            a.changed=a.attack=true;
        } else if(a.id==e.id) {
            if(e.kind==AY_OFF) {engine.stop(i,s);a={};}
            else {
                a.target=e.value;a.remaining=e.duration;
                a.delta=(a.target-a.pitch)/double(e.duration);
            }
        }
    }
    int32_t process(float* output,U frames,const AyEvent* events,U count) {
        if(!output || !frames || frames>AY_MAX_BLOCK) return AY_INVALID;
        std::fill_n(output,frames*2,0.f);
        if(count>AY_MAX_EVENTS || (count && !events)) return AY_INVALID;
        for(U j=0;j<count;j++)
            if(events[j].frame>=frames || (j && events[j].frame<events[j-1].frame) ||
               !eventValid(events[j])) return AY_INVALID;
        U j=0;
        for(U frame=0;frame<frames;++frame) {
            while(j<count && events[j].frame==frame) event(events[j++]);
            for(U i=0;i<n;i++) {
                auto& a=v[i];
                if(a.id && a.changed) {
                    engine.update(i,a,s);
                    a.changed=a.attack=false;
                }
            }
            float l=0,r=0;
            if(!engine.frame(s,l,r)) {
                reset();std::fill_n(output,frames*2,0.f);return AY_BUSY;
            }
            const auto gain=s.at(AY_GLOBAL,level);
            output[2*frame]=std::clamp(gain*l,-1.f,1.f);
            output[2*frame+1]=std::clamp(gain*r,-1.f,1.f);
            for(U i=0;i<n;i++) if(v[i].id) v[i].advance(s,i,rate);
        }
        return AY_OK;
    }
    static constexpr U pairs=[] {
        U z=0;
        for(auto& p:Chip::params) z+=p.lanes?std::popcount(p.lanes):1;
        return z;
    }();
    static constexpr U fixed=24+12*pairs;
    static_assert(fixed+maxBytes<=AY_MAX_STATE);
    U save(Byte* dst,U cap) const {
        U size=fixed+s.count;
        if(!dst) return size;
        if(cap<size) return 0;
        auto p=dst;
        put(p,0x53505941);put(p,1);put(p,Chip::tag);put(p,pairs);put(p,s.count);
        each([&](auto& x,U lane) {
            put(p,lane);put(p,x.id);put(p,std::bit_cast<U>(s.at(lane,x.id)));
        });
        std::memcpy(p,s.bytes,s.count);p+=s.count;
        put(p,hash({dst,size-4}));
        return size;
    }
    int32_t load(const Byte* src,U size) {
        if(!src || size<fixed || size>fixed+maxBytes) return AY_INVALID;
        auto p=src;
        if(take(p)!=0x53505941 || take(p)!=1 || take(p)!=Chip::tag ||
           take(p)!=pairs || take(p)!=size-fixed) return AY_INVALID;
        const Byte* end=src+size-4;
        if(hash({src,size-4})!=take(end)) return AY_INVALID;
        Settings next{};
        bool seen[AY_MAX_LANES+1][AY_MAX_PARAMS]{};
        for(U j=0;j<pairs;++j) {
            U lane=take(p),id=take(p);
            float val=std::bit_cast<float>(take(p));
            if(!known(lane,id) || !valid(*lookup[id],val)) return AY_INVALID;
            bool& duplicate=seen[lane==AY_GLOBAL?AY_MAX_LANES:lane][id];
            if(duplicate) return AY_INVALID;
            duplicate=true;next.at(lane,id)=val;
        }
        next.count=size-fixed;
        if constexpr(requires { Chip::bankValid(next.count); }) {
            if(!Chip::bankValid(next.count)) return AY_INVALID;
        } else if(!Chip::sampleValid(next.count)) return AY_INVALID;
        std::memcpy(next.bytes,p,next.count);
        s=next;reset();return AY_OK;
    }
public:
    static const AyApi* api(U version) {
        static constexpr AyApi descriptor{
            1,sizeof(AyApi),Chip::id,Chip::name,n,U(Chip::params.size()),U(Chip::patches.size()),
            Chip::maxSample,Chip::lanes.data(),Chip::params.data(),Chip::patches.data(),
            [](U sr)->void* {return sr>=8000 && sr<=192000 ? new(std::nothrow) Device(sr):nullptr;},
            [](void* p){delete static_cast<Device*>(p);},
            [](void* p){if(p) self(p).reset();},
            [](void* p,float* b,U f,const AyEvent* e,U c)->int32_t {
                return p?self(p).process(b,f,e,c):AY_INVALID;},
            [](const void* p,U i,U id,float* dst)->int32_t {
                if(!p || !dst || !known(i,id)) return AY_INVALID;
                *dst=self(p).s.at(i,id);return AY_OK;},
            [](void* p,U i,U id,float x)->int32_t {
                if(!p || !known(i,id) || !valid(*lookup[id],x)) return AY_INVALID;
                self(p).s.at(i,id)=x;self(p).reset();return AY_OK;},
            [](void* p,U i,U id)->int32_t {
                if(!p || i>=n) return AY_INVALID;
                for(auto& preset:Chip::patches) if(preset.id==id && (preset.lanes&(1u<<i))) {
                    auto& d=self(p);
                    for(auto& param:Chip::params) if(permitted(param,i)) d.s.at(i,param.id)=param.initial;
                    Chip::patch(d.s,i,id);d.reset();return AY_OK;
                }
                return AY_INVALID;},
            [](void* p,const Byte* src,U size)->int32_t {
                if(!p || !src || !size || size>Chip::maxSample || !Chip::sampleValid(size)) return AY_INVALID;
                auto& d=self(p);
                if constexpr(requires { Chip::install(d.s,src,size); }) Chip::install(d.s,src,size);
                else {d.s.count=size;std::memcpy(d.s.bytes,src,size);}
                d.reset();return AY_OK;},
            [](const void* p,Byte* dst,U cap)->U{return p?self(p).save(dst,cap):0;},
            [](void* p,const Byte* src,U size)->int32_t{return p?self(p).load(src,size):AY_INVALID;}
        };
        return version==1? &descriptor:nullptr;
    }
};
}
