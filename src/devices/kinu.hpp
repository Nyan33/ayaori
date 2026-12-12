// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <string_view>

namespace ayaori::devices {
// Values in musical units; no preset or table pointers on disk.
struct KinuPatch {
    int morphA=49,tuneA=0,morphB=83,tuneB=12,fineB=9,blend=29;
    int attack=8,decay=365,sustain=54,release=440;
    int cutoff=3900,edge=32,sweep=17,rate100=63,depth=16,spread=40;
    constexpr bool valid() const noexcept {
        auto in=[](int x,int lo,int hi){return x>=lo && x<=hi;};
        auto amount=[&](int x){return in(x,0,100);};
        return amount(morphA) && amount(morphB) && in(tuneA,-24,24) && in(tuneB,-24,24)
            && in(fineB,-100,100) && amount(blend) && in(attack,1,3000)
            && in(decay,5,3000) && amount(sustain) && in(release,5,4000)
            && in(cutoff,40,18000) && amount(edge) && in(sweep,-36,36)
            && in(rate100,5,2000) && amount(depth) && amount(spread);
    }
    bool operator==(const KinuPatch&) const=default;
};
struct KinuPreset { std::string_view name; KinuPatch patch; };
inline constexpr std::array KinuPresets{
    KinuPreset{"Shuttle",{ }},
    KinuPreset{"Copper bass",{51,-12,74,0,4,22, 3,240,61,125, 470,67,27,73,4,8}},
    KinuPreset{"Paper bells",{18,0,97,19,-5,37, 2,1120,9,1310, 7700,44,10,280,8,66}},
    KinuPreset{"Night ferry",{63,0,39,0,-13,49, 560,1650,72,2250, 1810,52,-7,14,54,78}},
    KinuPreset{"Folded lead",{80,0,50,12,-16,28, 12,230,78,215, 2800,38,12,522,16,29}},
    KinuPreset{"Reed pulse",{26,0,69,7,3,44, 24,140,68,470, 970,72,14,400,86,20}},
    KinuPreset{"Init • sine",{0,0,0,0,0,0, 4,75,100,60, 18000,0,0,100,0,0}},
};
static_assert([]{for(auto p:KinuPresets)if(!p.patch.valid())return false;return true;}());

struct KinuFrame {
    double morphA,morphB,blend,cutoff;
    explicit KinuFrame(const KinuPatch& p) noexcept :morphA(p.morphA),morphB(p.morphB),blend(p.blend),cutoff(p.cutoff){}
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
