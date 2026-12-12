// SPDX-License-Identifier: GPL-3.0-only
#include "kinu_fx_dsp.hpp"
#include <cmath>
#include <numbers>
#include <type_traits>

namespace ayaori::devices {
namespace {
constexpr double tau=2.*std::numbers::pi;
double damping(int hz,int rate){return 1.-std::exp(-tau*std::min(double(hz),.45*rate)/rate);}
}

void KinuChain::Drive::prepare(const KinuInsert& fx,int rate){
    const auto& p=fx.params;
    gain=std::pow(10.,p[0]/200.);bias=p[1]*.008;offset=std::tanh(bias);
    tone=damping(p[2],rate);cut=damping(13,rate);output=std::pow(10.,p[3]/200.);
    reset();
}
void KinuChain::Drive::reset() noexcept {
    for(int ch=0;ch<2;++ch)previous[ch]=low[ch]=dc[ch]=0.;
}
void KinuChain::Drive::continueFrom(const Drive& old) noexcept {
    for(int ch=0;ch<2;++ch){
        previous[ch]=old.previous[ch];low[ch]=old.low[ch];dc[ch]=old.dc[ch];
    }
}
void KinuChain::Drive::process(float* data,int count) noexcept {
    for(int i=0;i<2*count;++i){
        const int ch=i&1;
        const double x=data[i];
        // Evaluate both halves of the incoming segment before the tone
        // pole. Remove DC from asymmetric saturation, including at rest.
        const double y=.5*(std::tanh(gain*x+bias)+std::tanh(gain*(x+previous[ch])*.5+bias))-offset;
        previous[ch]=x;
        low[ch]+=tone*(y-low[ch]);dc[ch]+=cut*(low[ch]-dc[ch]);
        data[i]=float((low[ch]-dc[ch])*output);
    }
}
void KinuChain::Chorus::prepare(const KinuInsert& fx,int rate){
    auto& p=fx.params;
    speed=tau*p[0]/(100.*rate);
    depth=p[1]*rate*.0001;base=p[3]*rate*.001;width=std::numbers::pi*p[2]*.01;
    delay.resize(size_t(rate*.041)+4);reset();
}
void KinuChain::Chorus::reset() noexcept {cursor=valid=0;phase=0.;}
void KinuChain::Chorus::continueFrom(Chorus& old) noexcept {
    if(delay.size()!=old.delay.size())return;
    delay.swap(old.delay);cursor=old.cursor;valid=old.valid;phase=old.phase;
}
float KinuChain::Chorus::read(int ch,double at) const noexcept {
    auto tap=[&](int ago){
        if(ago<1||ago>valid)return 0.f;
        int idx=cursor-ago;
        return delay[idx<0?idx+int(delay.size()):idx][ch];
    };
    const int lower=int(at);
    return std::lerp(tap(lower),tap(lower+1),float(at-lower));
}
void KinuChain::Chorus::process(float* data,int count) noexcept {
    for(int i=0;i<2*count;i+=2){
        auto left=read(0,base+depth*std::sin(phase));
        auto right=read(1,base+depth*std::sin(phase+width));
        delay[cursor]={data[i],data[i+1]};
        data[i]=left;data[i+1]=right;
        phase+=speed;if(phase>=tau)phase-=tau;
        if(++cursor==int(delay.size()))cursor=0;
        valid=std::min(valid+1,int(delay.size()));
    }
}
void KinuChain::Processor::prepare(const KinuInsert& slot,int hz){
    id=slot.id;type=slot.type;mix=slot.mix;
    const auto& p=slot.params;
    switch(type){
    case KinuInsert::Drive:effect.emplace<Drive>().prepare(slot,hz);break;
    case KinuInsert::Chorus:effect.emplace<Chorus>().prepare(slot,hz);break;
    case KinuInsert::Eq:{
        Equalizer eq;eq.enabled=true;
        eq.bands[0]={Filter::LowShelf,120,p[0],71};
        eq.bands[3]={Filter::Bell,p[2],p[1],88};
        eq.bands[6]={Filter::HighShelf,7500,p[3],71};
        effect.emplace<Eq>().prepare(eq,hz);break;
    }
    case KinuInsert::Delay:
        effect.emplace<Echo>().prepare({true,false,false,p[0],720,0,100,p[1]},hz);
        tone=damping(p[2],hz);width=p[3]*.01;break;
    case KinuInsert::Room:
        effect.emplace<Room>().prepare({true,p[0],p[1],p[2],100},hz);
        width=p[3]*.01;break;
    case KinuInsert::Comp:
        effect.emplace<Comp>().prepare({true,p[0],p[1],p[2],p[3],60,0},hz);break;
    }
}
void KinuChain::Processor::reset() noexcept {
    low[0]=low[1]=0.;std::visit([](auto& unit){unit.reset();},effect);
}
void KinuChain::Processor::continueFrom(Processor& old) noexcept {
    if(type!=old.type||id!=old.id)return;
    std::visit([&](auto& unit){
        using Kind=std::remove_cvref_t<decltype(unit)>;
        if(auto* prior=std::get_if<Kind>(&old.effect))unit.continueFrom(*prior);
    },effect);
    low[0]=old.low[0];low[1]=old.low[1];
}
void KinuChain::Processor::process(const ClockMap& clock,int first,int count,float* audio) noexcept {
    std::visit([&](auto& processor){
        using Kind=std::remove_cvref_t<decltype(processor)>;
        if constexpr(std::is_same_v<Kind,Echo>)processor.process(clock,first,count,audio);
        else processor.process(audio,count);
    },effect);
    if(type==KinuInsert::Delay||type==KinuInsert::Room){
        for(int i=0;i<2*count;i+=2){
            for(int ch=0;ch<2;++ch)low[ch]+=tone*(audio[i+ch]-low[ch]);
            auto mono=.5*(low[0]+low[1]),side=.5*(low[0]-low[1])*width;
            audio[i]=float(mono+side);audio[i+1]=float(mono-side);
        }
    }
}
void KinuChain::prepare(const KinuFx& rack,int sampleRate){
    if(!rack.valid()||sampleRate<8000||sampleRate>192000)throw std::invalid_argument("Invalid instrument effects");
    active.clear();active.reserve(rack.count);rate=sampleRate;
    for(int i=0;i<rack.count;++i){
        const auto& fx=rack.slotsByOrder[i];
        if(fx.enabled)active.emplace_back().prepare(fx,rate);
    }
}
void KinuChain::reset() noexcept {for(auto& processor:active)processor.reset();}
void KinuChain::continueFrom(KinuChain& old) noexcept {
    if(old.rate!=rate)return;
    for(auto& now:active)for(auto& prior:old.active)
        if(now.id==prior.id){now.continueFrom(prior);break;}
}
void KinuChain::process(const ClockMap& clock,int first,int frames,float* audio) noexcept {
    if(active.empty())return;
    std::array<float,2*Block> dry;
    while(frames>0){
        int n=std::min(frames,Block);
        for(auto& fx:active){
            if(fx.mix<100)std::copy_n(audio,2*n,dry.data());
            fx.process(clock,first,n,audio);
            if(!fx.mix)std::copy_n(dry.data(),2*n,audio);
            else for(int i=0;i<2*n;++i){
                auto wet=std::isfinite(audio[i])?std::clamp(audio[i],-1.e12f,1.e12f):0.f;
                audio[i]=fx.mix==100?wet:std::lerp(dry[i],wet,fx.mix*.01f);
            }
        }
        audio+=2*n;first+=n;frames-=n;
    }
}
} // namespace ayaori::devices
