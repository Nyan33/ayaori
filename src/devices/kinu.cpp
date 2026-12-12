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
    ratioA=std::exp2(p.tuneA/12.);
    ratioB=std::exp2((p.tuneB*100+p.fineB)/1200.);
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
double KinuSignal::held(int age) const noexcept {
    if(age<attack)return age/double(attack);
    if(age>=attack+decay)return patch.sustain*.01;
    return std::lerp(patch.sustain*.01,1.,square(1.-(age-attack)/double(decay)));
}
double KinuSignal::envelope(int age,int gate) const noexcept {
    if(age<0||age>=gate+release)return 0.;
    return age<gate?held(age):held(gate)*square(1.-(age-gate)/double(release));
}
Pair KinuSignal::at(double cycles,double hz,int age,int gate,KinuFrame v) const noexcept {
    const double amp=envelope(age,gate);
    if(amp<=0.)return {};
    const double motion=patch.depth ? .5*patch.depth*std::sin(age*speed) : 0.;
    v.morphA+=motion;v.morphB-=motion;
    if(patch.sweep||motion)v.cutoff*=std::exp2(amp*patch.sweep/12.+motion*.018);
    const auto voice=oscillators(cycles,hz,v);
    return {amp*voice.left,amp*voice.right};
}
} // namespace ayaori::devices
