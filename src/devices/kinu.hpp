// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../../samples.hpp"
#include "kinu_fx.hpp"
#include <array>
#include <utility>
#include <string_view>

namespace ayaori::devices {
// A file is retained when switching back to a table. Only validated PCM
// is owned; no source path is resolved from project or patch data.
struct KinuSource {
    SamplePtr audio;
    bool sample{},tracking=true,loop{};
    int gain=100,pan{},root=60;
    // Absolute half-open source frame ranges. A one-shot respects the
    // amplitude gate; a forward loop can leave a transient outside it.
    int first{},last{},loopIn{},loopOut{},fadeMs=0;
    void load(SamplePtr data,int key){
        audio=std::move(data);sample=true;root=key;tracking=true;
        first=loopIn=fadeMs=0;last=loopOut=audio?audio->frames():0;loop=false;
    }
    bool valid() const noexcept {
        if(gain<0||gain>100||pan< -100||pan>100||root<0||root>127||fadeMs<0||fadeMs>250)return false;
        if(!audio)return !sample&&!loop&&!first&&!last&&!loopIn&&!loopOut&&!fadeMs;
        return audio->valid()&&first>=0&&first<=loopIn&&loopIn<loopOut&&loopOut<=last&&last<=audio->frames();
    }
    bool operator==(const KinuSource& b) const noexcept {
        return sample==b.sample&&tracking==b.tracking&&loop==b.loop&&gain==b.gain&&pan==b.pan&&root==b.root&&
            first==b.first&&last==b.last&&loopIn==b.loopIn&&loopOut==b.loopOut&&fadeMs==b.fadeMs&&
            (audio==b.audio||(audio&&b.audio&&*audio==*b.audio));
    }
};
// Integer values are stable on disk. A macro can fan out to several
// destinations. Amount is additive, bipolar, in percent of destination span.
struct KinuRoute {
    enum Source { None,Macro1,Macro2,Macro3,Macro4,Lfo,Envelope,Velocity,Key };
    enum Target { Cutoff,Blend,MorphA,MorphB,StartA,StartB,GainA,GainB,PanA,PanB };
    int from=None,to=Cutoff,amount=35;
    bool enabled=true;
    bool operator==(const KinuRoute&) const=default;
    static constexpr bool onset(int target){return target==StartA||target==StartB;}
    static constexpr bool allowed(int source,int target){
        return source>=None&&source<=Key&&target>=Cutoff&&target<=PanB&&
            !(onset(target)&&(source==Lfo||source==Envelope));
    }
    bool valid() const noexcept {return allowed(from,to)&&amount>=-100&&amount<=100;}
    bool active() const noexcept {return enabled&&from!=None&&amount!=0;}
};
inline constexpr int KinuMacros=4,KinuRoutes=8;
// Values in musical units; no preset or table pointers on disk.
struct KinuPatch {
    int morphA=49,tuneA=0,morphB=83,tuneB=12,fineB=9,blend=29;
    int attack=8,decay=365,sustain=54,release=440;
    int cutoff=3900,edge=32,sweep=17,rate100=63,depth=16,spread=40;
    std::array<KinuSource,2> osc{};
    int fineA=0;
    std::array<int,KinuMacros> macro{};
    std::array<KinuRoute,KinuRoutes> routes{};
    KinuFx fx;
    bool expanded() const noexcept {
        return fineA || osc[0]!=KinuSource{} || osc[1]!=KinuSource{} ||
               macro!=decltype(macro){} || routes!=decltype(routes){} || fx!=KinuFx{};
    }
    bool valid() const noexcept {
        auto in=[](int x,int lo,int hi){return x>=lo && x<=hi;};
        auto amount=[&](int x){return in(x,0,100);};
        for(int x:macro)if(!amount(x))return false;
        for(auto& row:routes)if(!row.valid())return false;
        return amount(morphA) && amount(morphB) && in(tuneA,-24,24) && in(tuneB,-24,24)
            && in(fineB,-100,100) && amount(blend) && in(attack,1,3000)
            && in(decay,5,3000) && amount(sustain) && in(release,5,4000)
            && in(cutoff,40,18000) && amount(edge) && in(sweep,-36,36)
            && in(rate100,5,2000) && amount(depth) && amount(spread)
            && in(fineA,-100,100) && osc[0].valid() && osc[1].valid() && fx.valid();
    }
    bool operator==(const KinuPatch&) const=default;
};
struct KinuPreset { std::string_view name; KinuPatch patch; };
inline const std::array KinuPresets{
    KinuPreset{"Shuttle",{ }},
    KinuPreset{"Copper bass",{51,-12,74,0,4,22, 3,240,61,125, 470,67,27,73,4,8}},
    KinuPreset{"Paper bells",{18,0,97,19,-5,37, 2,1120,9,1310, 7700,44,10,280,8,66}},
    KinuPreset{"Night ferry",{63,0,39,0,-13,49, 560,1650,72,2250, 1810,52,-7,14,54,78}},
    KinuPreset{"Folded lead",{80,0,50,12,-16,28, 12,230,78,215, 2800,38,12,522,16,29}},
    KinuPreset{"Reed pulse",{26,0,69,7,3,44, 24,140,68,470, 970,72,14,400,86,20}},
    KinuPreset{"Init • sine",{0,0,0,0,0,0, 4,75,100,60, 18000,0,0,100,0,0}},
};


struct KinuFrame {
    double morphA,morphB,blend,cutoff;
    std::array<double,KinuMacros> macro{},onset{};
    std::array<double,2> shift{},gain{},pan{};
    double velocity=1.,key=.5;
    explicit KinuFrame(const KinuPatch& p) noexcept :morphA(p.morphA),morphB(p.morphB),blend(p.blend),cutoff(p.cutoff){
        for(int i=0;i<KinuMacros;++i)macro[i]=onset[i]=p.macro[i];
    }
};
struct Pair { double left,right; };

// The bank is initialized once, during control-thread preparation.
// Rendering is purely positional: the same phase, pitch, and controls
// yield the same result after a seek or a host block-size change.
class KinuSignal {
    struct TableBank;
    const TableBank* bank=nullptr;
    KinuPatch patch;
    int rate=0,attack=0,decay=0,release=0;
    double ratioA=1,ratioB=1,speed=0;
    double held(int age) const noexcept;
    std::array<double,2> stride{},tuned{};
    bool layered{},routed{};
    void matrix(KinuFrame&,double amp,int age) const noexcept;
    Pair source(int index,double cycles,double hz,int age,const KinuFrame&) const noexcept;
    Pair mix(double cycles,double hz,int age,const KinuFrame&) const noexcept;
public:
    void prepare(KinuPatch,int rateHz);
    int releaseFrames() const noexcept {return release;}
    double envelope(int age,int gate) const noexcept;
    // Manual oscillator view ignores the filter, not the table interpolation.
    double wave(double cycles,double morph) const noexcept;
    Pair oscillators(double cycles,double hz,const KinuFrame&) const noexcept;
    Pair at(double cycles,double hz,int age,int gate,KinuFrame) const noexcept;
};
} // namespace ayaori::devices
