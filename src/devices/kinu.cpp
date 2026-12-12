// SPDX-License-Identifier: GPL-3.0-only
#include "kinu.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace ayaori::devices {
namespace {
constexpr double tau=2*std::numbers::pi;
constexpr int cells=2048, levels=10, shapes=5;
double square(double v){return v*v;}
// Five original spectra from the same phase reference. No period contains
// a DC term. The two middle profiles retain odd and even harmonics in very
// different proportions, avoiding an abrupt jump between "basic waves".
double weight(int shape,int h){
    switch(shape){
    case 0:return h==1 ? 1. : 0.;
    case 1:return h%2?(h%4==1?1.:-1.)/square(h):0.;
    case 2:return 1./h;
    case 3:return h%2 ? 1./h : 0.;
    default:
        return (h==1?.8:0.) + (1.3*std::exp(-square((h-4.)/1.1))
                               +.85*std::exp(-square((h-10.)/2.1))
                               +.33*std::exp(-square((h-21.)/4.7)))/std::sqrt(h);
    }
}
}
struct KinuSignal::TableBank {
    // Mip k contains only harmonic numbers <= 2^k. A single scale factor
    // per spectrum preserves fundamental level while the low-pass opens.
    using Table=std::array<float,cells+1>;
    std::array<std::array<Table,levels>,shapes> values{};
    TableBank(){
        std::array<double,cells> sine{};
        for(int i=0;i<cells;++i)sine[i]=std::sin(tau*i/cells);
        for(int s=0;s<shapes;++s){
            std::array<double,cells> sum{};
            int h=1;
            double peak=0;
            for(int band=0;band<levels;++band){
                for(;h<=(1<<band);++h){
                    double amount=weight(s,h);
                    if(std::abs(amount)<1.e-10)continue;
                    for(int i=0;i<cells;++i)sum[i]+=amount*sine[(h*i)&(cells-1)];
                }
                auto& wave=values[s][band];
                for(int i=0;i<cells;++i){
                    peak=std::max(peak,std::abs(sum[i]));
                    wave[i]=float(sum[i]);
                }
                wave[cells]=wave[0];
            }
            for(auto& w:values[s])for(auto& x:w)x=float(x/peak);
        }
    }
    double get(double cycles,double morph,double hz,double cutoff,double rate,double edge) const noexcept {
        if(!(hz>0) || hz>=.49*rate)return 0.;
        const double cell=(cycles-std::floor(cycles))*cells;
        const int i=std::min(int(cell),cells-1);
        const double shape=std::clamp(morph,0.,100.)*(shapes-1)*.01;
        const int j=std::min(int(shape),shapes-2);
        auto pair=[&](int octave){
            auto tap=[&](const Table& t){return std::lerp(double(t[i]),double(t[i+1]),cell-i);};
            return std::lerp(tap(values[j][octave]),tap(values[j+1][octave]),shape-j);
        };
        // Spectral low-pass: interpolate two harmonic ceilings one octave
        // apart. The higher one must be completely under Nyquist. Edge adds
        // only the moving band, not DC or a gain change on the whole voice.
        const double ratio=std::min(cutoff,.49*rate)/hz;
        if(ratio<2.)return pair(0)*square(.5*ratio)*std::min(1.,(.49*rate-hz)/(.06*rate));
        const double band=std::clamp(std::log2(ratio)-1.,0.,double(levels-1));
        const int k=std::min(int(band),levels-2);
        const double lo=pair(k),hi=pair(k+1);
        const double lower=k?pair(k-1):lo;
        const double base=std::lerp(lo,hi,band-k);
        return base+edge*.01*std::lerp(lo-lower,hi-lo,band-k);
    }
};
void KinuSignal::prepare(KinuPatch p,int sampleRate){
    if(!p.valid()||sampleRate<8000||sampleRate>192000)throw std::invalid_argument("Invalid Kinu voice");
    static const TableBank shared;
    bank=&shared;patch=p;rate=sampleRate;
    auto frames=[&](int ms){return (ms*rate+500)/1000;};
    attack=frames(p.attack);decay=frames(p.decay);release=frames(p.release);
    ratioA=std::exp2((p.tuneA*100+p.fineA)/1200.);
    ratioB=std::exp2((p.tuneB*100+p.fineB)/1200.);
    routed=std::any_of(p.routes.begin(),p.routes.end(),[](auto& row){return row.active();});
    layered=routed||p.fineA||p.osc[0]!=KinuSource{}||p.osc[1]!=KinuSource{};
    tuned={ratioA,ratioB};
    for(int i=0;i<2;++i){
        auto& src=p.osc[i];
        if(!src.audio)continue;
        // A pitch slide contributes integrated cycles, not current Hz × age.
        // Fixed pitch still follows the oscillator's own Tune and Fine.
        const double base=440.*std::exp2((src.root-69)/12.);
        stride[i]=src.audio->rate*tuned[i]/(src.tracking?base:double(rate));
    }
    speed=tau*p.rate100/(100.*rate);
}
double KinuSignal::wave(double cycles,double morph) const noexcept {
    return bank->get(cycles,morph,1.,1024.,48000.,0.);
}
Pair KinuSignal::oscillators(double cycles,double hz,const KinuFrame& v) const noexcept {
    const double b=v.blend*.01,a=1.-b;
    const double x=a?bank->get(cycles*ratioA,v.morphA,hz*ratioA,v.cutoff,rate,patch.edge)*a:0.;
    const double y=b?bank->get(cycles*ratioB+.125,v.morphB,hz*ratioB,v.cutoff,rate,patch.edge)*b:0.;
    const double width=.01*patch.spread;
    return {x+(1.-width)*y,(1.-width)*x+y};
}
namespace {
// Work in fractional source frames. Neighbours are resolved *inside*
// the region; a frame immediately after End must never leak in.
Pair fetch(const Sample& audio,double pos,int boundary,int wrap) noexcept {
    const int frame=int(pos);
    const int next=frame+1<boundary?frame+1:wrap;
    const auto fraction=pos-frame;
    const auto channel=[&](int ch){
        double a=audio.pcm[frame*audio.channels+ch];
        double b=next<0?0.:audio.pcm[next*audio.channels+ch];
        return (a+fraction*(b-a))/32768.;
    };
    const auto l=channel(0);
    return {l,audio.channels==1?l:channel(1)};
}
Pair playback(const KinuSource& src,double cursor,double first) noexcept {
    if(cursor<first)return {};
    if(!src.loop){
        if(cursor>=src.last)return {};
        return fetch(*src.audio,cursor,src.last,-1);
    }
    const int span=src.loopOut-src.loopIn;
    const int overlap=std::min(span/2,(src.fadeMs*src.audio->rate+500)/1000);
    const int start=src.loopIn+overlap;
    if(cursor>=src.loopOut)
        cursor=start+std::fmod(cursor-src.loopOut,double(span-overlap));
    // fmod + an integer may round up to the exclusive boundary.
    if(cursor>=src.loopOut)cursor=start;
    auto a=fetch(*src.audio,cursor,src.loopOut,overlap?src.loopOut-1:start);
    if(overlap&&cursor>=src.loopOut-overlap){
        const double head=cursor-(src.loopOut-overlap);
        const auto b=fetch(*src.audio,src.loopIn+head,src.loopOut,-1);
        // A complementary overlap avoids a gain bump in periodic material.
        const auto t=head/overlap;
        a.left=std::lerp(a.left,b.left,t);a.right=std::lerp(a.right,b.right,t);
    }
    return a;
}
}
Pair KinuSignal::source(int index,double cycles,double hz,int age,const KinuFrame& v) const noexcept {
    const auto& src=patch.osc[index];
    Pair pair;
    if(src.sample){
        // Start is sampled on note-on. Automation can address the next
        // transient without chasing a held note through the source file.
        const auto limit=(src.loop?src.loopOut:src.last)-1;
        const double start=src.first+std::clamp(v.shift[index]*.01,0.,1.)*(limit-src.first);
        const double pos=start+(src.tracking?cycles:double(age))*stride[index];
        pair=playback(src,pos,start);
        // A causal source-space FIR. Its finite support keeps direct seeks,
        // playback blocks and offline renders in phase. Do not ring across
        // the end of a one-shot or reach before the chosen transient.
        const double cutoff=std::clamp(v.cutoff,40.,18000.);
        if(cutoff<18000.&&(src.loop||pos<src.last)){
            const double advance=(src.tracking?hz/rate:1.)*stride[index];
            const double step=std::max(.25,advance*rate/(cutoff*6.));
            const double strength=std::min(1.,(18000.-cutoff)/6000.);
            auto a=playback(src,pos-step,start),b=playback(src,pos-2.*step,start),c=playback(src,pos-3.*step,start);
            auto low=[&](double x,double y,double z,double w){
                const auto average=(x+3.*y+3.*z+w)*.125;
                return std::lerp(x,average+(y-average)*patch.edge*.006,strength);
            };
            pair={low(pair.left,a.left,b.left,c.left),low(pair.right,a.right,b.right,c.right)};
        }
    }else{
        const auto x=bank->get(cycles*tuned[index]+(index?.125:0.),index?v.morphB:v.morphA,
                               hz*tuned[index],v.cutoff,rate,patch.edge);
        pair={x,x};
    }
    const double level=std::clamp(src.gain+v.gain[index],0.,100.)*.01;
    const double pan=std::clamp(src.pan+v.pan[index],-100.,100.)*.01;
    pair.left*=level*std::min(1.,1.-pan);
    pair.right*=level*std::min(1.,1.+pan);
    return pair;
}
Pair KinuSignal::mix(double cycles,double hz,int age,const KinuFrame& v) const noexcept {
    if(!layered)return oscillators(cycles,hz,v);
    const double b=v.blend*.01,a=1.-b;
    const Pair x=a?source(0,cycles,hz,age,v):Pair{};
    const Pair y=b?source(1,cycles,hz,age,v):Pair{};
    const double width=.01*patch.spread;
    return {a*x.left+(1.-width)*b*y.left,(1.-width)*a*x.right+b*y.right};
}
double KinuSignal::held(int age) const noexcept {
    if(age<attack)return age/double(attack);
    if(age>=attack+decay)return patch.sustain*.01;
    return std::lerp(patch.sustain*.01,1.,square(1.-(age-attack)/double(decay)));
}
double KinuSignal::envelope(int age,int gate) const noexcept {
    if(age<0||age>=gate+release)return 0.;
    return age<gate?held(age):held(gate)*square(1.-(age-gate)/double(release));
}
void KinuSignal::matrix(KinuFrame& v,double amp,int age) const noexcept {
    using R=KinuRoute;
    double octaves=0;
    for(const auto& route:patch.routes){
        if(!route.active())continue;
        double source=0.;
        switch(route.from){
        case R::Macro1:case R::Macro2:case R::Macro3:case R::Macro4:
            source=(R::onset(route.to)?v.onset:v.macro)[route.from-1]*.01;break;
        case R::Lfo:source=std::sin(age*speed);break;
        case R::Envelope:source=amp;break;
        case R::Velocity:source=v.velocity;break;
        case R::Key:source=v.key;break;
        }
        const double value=route.amount*source;
        switch(route.to){
        case R::Cutoff:octaves+=value*.05;break;
        case R::Blend:v.blend+=value;break;
        case R::MorphA:v.morphA+=value;break;
        case R::MorphB:v.morphB+=value;break;
        case R::StartA:case R::StartB:v.shift[route.to-R::StartA]+=value;break;
        case R::GainA:case R::GainB:v.gain[route.to-R::GainA]+=value;break;
        case R::PanA:case R::PanB:v.pan[route.to-R::PanA]+=value;break;
        }
    }
    if(octaves)v.cutoff=std::clamp(v.cutoff*std::exp2(octaves),40.,18000.);
    v.blend=std::clamp(v.blend,0.,100.);
}
Pair KinuSignal::at(double cycles,double hz,int age,int gate,KinuFrame v) const noexcept {
    const double amp=envelope(age,gate);
    if(amp<=0.)return {};
    const double motion=patch.depth ? .5*patch.depth*std::sin(age*speed) : 0.;
    v.morphA+=motion;v.morphB-=motion;
    if(patch.sweep||motion)v.cutoff*=std::exp2(amp*patch.sweep/12.+motion*.018);
    if(routed)matrix(v,amp,age);
    const auto voice=mix(cycles,hz,age,v);
    return {amp*voice.left,amp*voice.right};
}
} // namespace ayaori::devices
