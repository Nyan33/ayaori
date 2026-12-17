// SPDX-License-Identifier: GPL-3.0-only
#include "ay_preview.hpp"
#include "ay_runtime.hpp"
#include "src/devices/player.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace ui::native {
static_assert(std::atomic<void*>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free);

struct Audition::Patch {
    static constexpr unsigned Voices=32,Capacity=64;
    static constexpr int Tap=Rate*2/5,Tail=Rate/5;
    struct Input { unsigned slot; int midi,command; float velocity; bool timed; unsigned serial; };
    static_assert(3*Capacity+Voices<=AY_MAX_EVENTS);
    // Ties both the loader's pinned image and the media lifetime to the DSP.
    std::shared_ptr<const Program> code;
    std::shared_ptr<const AyBinding> binding;
    std::shared_ptr<const sdk::Bank> media;
    int track;
    unsigned session;
    uint32_t parameter;
    int program;
    sdk::Instance synth;
    Patch(int t,unsigned gen,std::shared_ptr<const Program> c,std::shared_ptr<const AyBinding> b,
          std::shared_ptr<const sdk::Bank> bank,uint32_t param,int value)
        :code(std::move(c)),binding(std::move(b)),media(std::move(bank)),track(t),session(gen),
         parameter(param),program(value),synth(*code->module,Rate){
        code->restore(synth,*binding,media);
        if(parameter && !synth.set(parameter,float(program)))throw std::runtime_error("Program unavailable in this bank");
        synth.reset();
    }

    // UI: owner 0 (timed preview) reserves slot 0. No user/plug-in ID is
    // passed directly to a processor as a voice ID.
    std::array<uint64_t,Voices> owners{};
    unsigned nextSerial=0;
    std::array<Input,Capacity> queue{};
    alignas(64) std::atomic<unsigned> published{},audible{};
    alignas(64) std::atomic<unsigned> consumed{};
    bool push(uint64_t owner,int midi,float velocity,int command,bool timed) {
        unsigned i=0;
        if(owner){
            for(i=1;i<Voices && owners[i]!=owner;++i){}
            if(i==Voices){
                if(!velocity)return true; // stale release
                for(i=1;i<Voices && owners[i];++i){}
                if(i==Voices)return false;
            }
        }
        const unsigned at=published.load(std::memory_order_relaxed);
        if(at-consumed.load(std::memory_order_acquire)>=Capacity)return false;
        owners[i]=velocity?owner:0;
        if(++nextSerial==0)++nextSerial;
        queue[at%Capacity]={i,midi,command,velocity,timed,nextSerial};
        const bool released=!velocity && std::none_of(owners.begin(),owners.end(),[](auto n){return n!=0;});
        audible.store(released?0:nextSerial);
        published.store(at+1,std::memory_order_release);
        return true;
    }

    // Audio only. At most one bounded queue snapshot, even during a flood
    // of mouse events. Retrigger releases the OLD voice before a fresh ID.
    struct Voice { uint32_t id=0; int midi=0,gate=0; };
    std::array<Voice,Voices> voices{};
    uint64_t position=0;
    uint32_t nextId=0;
    int tail=0;
    unsigned serial=0;
    std::array<AyEvent,AY_MAX_EVENTS> batch{};
    std::array<float,AY_MAX_BLOCK*2> pcm{};
    uint32_t id() noexcept {if(++nextId==0)++nextId;return nextId;}
    bool render(float* out,int frames,const Plan* plan,devices::Player* graph,int pos) noexcept {
        const unsigned end=published.load(std::memory_order_acquire);
        unsigned read=consumed.load(std::memory_order_relaxed);
        if(read==end && !tail)return false;
        unsigned count=0;
        auto off=[&](Voice& v){
            if(v.id)batch[count++]={0,AY_OFF,0,v.id,0,float(v.midi),0,0};
            v={};
        };
        while(read!=end){
            const auto& e=queue[read++%Capacity];
            serial=e.serial;
            auto& v=voices[e.slot];
            if(!e.velocity){
                // Even a down/up pair in one device read must be audible.
                if(v.id)v.gate=v.gate==-2 ? Rate/200 : 0;
                continue;
            }
            off(v);
            if(e.command>=0)batch[count++]={0,AY_ON,0,id(),0,float(e.command),1,0};
            v={id(),e.midi,e.timed?Tap:-2};
            batch[count++]={0,AY_ON,0,v.id,0,float(e.midi),e.velocity,0};
        }
        consumed.store(read,std::memory_order_release);
        const bool route=plan && track>=0 && track<MaxTracks && plan->usesAy[track];
        const float level=route?(graph?1.f:plan->master*.01f)*plan->vstGain[track]*.01f:0.f;
        const float left=route?level*std::min(1.f,(100-plan->balance[track])/50.f):0.f;
        const float right=route?level*std::min(1.f,plan->balance[track]/50.f):0.f;
        while(frames>0){
            int n=std::min(frames,int(AY_MAX_BLOCK));
            bool held=false;
            for(auto& v:voices)if(v.id){
                if(v.gate==0){off(v);continue;}
                if(v.gate==-2)v.gate=-1;
                if(v.gate>0)n=std::min(n,v.gate);
                held=true;
            }
            if(held || count)tail=Tail;
            if(!tail)break;
            if(!held)n=std::min(n,tail);
            AyBlockV2 block{sizeof(AyBlockV2),uint32_t(n),position,nullptr,pcm.data(),
                            count?batch.data():nullptr,count,0};
            if(synth.process(block)!=AY_OK){
                voices={};tail=0;position=0;synth.reset();
                unsigned latest=serial;audible.compare_exchange_strong(latest,0);
                return false;
            }
            for(int i=0;i<n;++i){
                // Short ramps only at the outside edges, not each block.
                const float env=std::min(1.f,float(position+i+1)/48)*std::min(1.f,float(tail-i)/144);
                pcm[2*i]=std::clamp(pcm[2*i],-1.f,1.f)*left*env;
                pcm[2*i+1]=std::clamp(pcm[2*i+1],-1.f,1.f)*right*env;
            }
            if(route && graph)graph->monitor(*plan,track,pos,pcm.data(),n,out,session);
            else for(int i=0;i<2*n;++i)out[i]+=pcm[i];
            for(auto& v:voices)if(v.gate>0)v.gate-=n;
            count=0;position+=n;out+=2*n;frames-=n;
            if(!held){
                tail-=n;
                if(!tail){
                    synth.reset();position=0;
                    unsigned latest=serial;audible.compare_exchange_strong(latest,0);
                }
            }
        }
        return true;
    }
};

Audition::Audition()=default;
Audition::~Audition()=default;
void Audition::prepare(int track,std::shared_ptr<const Program> code,std::shared_ptr<const AyBinding> binding,
                       std::shared_ptr<const sdk::Bank> bank,uint32_t parameter,int program){
    if(current && current->track==track && current->binding==binding && current->code==code &&
       current->media==bank && current->parameter==parameter && current->program==program)return;
    stop();
    if(++session==0)++session;
    current=std::make_unique<Patch>(track,session,std::move(code),std::move(binding),std::move(bank),parameter,program);
    visible.store(current.get());
}
bool Audition::note(uint64_t owner,int midi,float velocity,int command,bool timed){
    if(!current || midi<0 || midi>127 || !(velocity>0 && velocity<=1))return false;
    if(current->push(owner,midi,velocity,command,timed))return true;
    stop();return false; // fail closed; no held notes on queue overflow
}
bool Audition::release(uint64_t owner){
    if(!current || current->push(owner,0,0,-1,false))return true;
    stop();return false;
}
bool Audition::active() const {return current && current->audible.load()!=0;}
void Audition::collect(){
    if(retired && retired.get()!=reading.load())retired.reset();
}
void Audition::stop(){
    visible.store(nullptr);
    if(current && current.get()==reading.load())retired=std::move(current);
    else current.reset();
}
bool Audition::mix(float* out,int frames,const Plan* plan,devices::Player* graph,int pos) noexcept{
    // One hazard slot. After unpublishing, the UI can reclaim immediately
    // unless this callback has pinned the patch. Recheck *before* dereference.
    // These loads/stores must be sequentially consistent. Never wait or free.
    auto* p=visible.load();
    if(!p)return false;
    reading.store(p);
    const bool played=p==visible.load() && p->render(out,frames,plan,graph,pos);
    reading.store(nullptr);
    return played;
}
}
