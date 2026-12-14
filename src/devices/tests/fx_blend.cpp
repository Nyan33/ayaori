// SPDX-License-Identifier: GPL-3.0-only
#include "../fx_dsp.hpp"
#include "check.hpp"
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static std::vector<float> run(const FxBus& b,const std::vector<float>& in) {
    auto out=in;
    FxChain chain;
    chain.prepare(b,48000);
    BusMeter levels;
    chain.process({120,48000,{}},0,int(out.size()/2),out.data(),levels);
    return out;
}
int main() {
    std::vector<float> input(48000);
    input[0]=1; input[1]=-.25f;
    FxBus bus;
    auto id=bus.append(Delay{true,false,false,100,720,0,100,0});
    auto* slot=bus.find(id);
    for (int mix : {0,30,100}) {
        slot->mix=mix;
        auto out=run(bus,input);
        const auto w=mix*.01;
        CHECK(std::abs(out[0]-(1-w))<1e-6 && std::abs(out[1]+.25*(1-w))<1e-6);
        CHECK(std::abs(out[9600]-w)<1e-6 && std::abs(out[9601]+.25*w)<1e-6);
        if (!mix) CHECK(out==input);
        std::cout << "Mix " << mix << "%: now L=" << out[0] << " R=" << out[1]
                  << " 100ms L=" << out[9600] << " R=" << out[9601] << "\n";
    }
    // A processor's own dry/wet are distinct from the host's blend.
    auto& d=bus.get<Delay>(id);
    d.dry=60;
    d.wet=50;
    slot->mix=30;
    auto out=run(bus,input);
    CHECK(std::abs(out[0]-.88)<1e-6 && std::abs(out[9600]-.15)<1e-6);
    slot->power(false);
    CHECK(run(bus,input)==input);
    for (int i=0;i<24000;++i) {
        input[2*i]=.81f*std::sin(.15f*i);
        input[2*i+1]=-.76f*std::cos(.07f*i);
    }
    for (const auto& descriptor:FxCatalog) {
        FxBus b;
        auto key=b.append(descriptor.type);
        if (descriptor.type==Fx::Utility) b.get<Utility>(key).balance=50;
        if (descriptor.type==Fx::Eq) b.get<Equalizer>(key).bands[3].gainDb10=65;
        if (descriptor.type==Fx::Delay) b.get<Delay>(key).ticks=120;
        if (descriptor.type==Fx::Limiter) b.get<Limiter>(key).inputDb10=75;
        auto reference=input;
        if(descriptor.type==Fx::Neptunia){
            const auto start=2*descriptor.latencyFrames;
            std::fill_n(reference.begin(),start,0.f);
            std::copy(input.begin(),input.end()-start,reference.begin()+start);
            // Real-time Run() inspects the insert before host compensation.
            // Neutral settings must be an exact but delayed through signal.
            CHECK(run(b,input)==reference);
            b.get<Neptunia>(key).transposeCents=700;
        }
        auto complete=run(b,input);
        CHECK(complete!=input);
        b.find(key)->mix=0;
        CHECK(run(b,input)==reference);
        b.find(key)->mix=30;
        auto parallel=run(b,input);
        for (size_t j=0;j<input.size();++j)
            CHECK(std::abs(parallel[j]-(.7*reference[j]+.3*complete[j]))<1e-6);
        b.find(key)->power(false);
        CHECK(run(b,input)==input);
    }
    std::cout << "Seven distinct sends: all 30% blends verified at every sample\n";
}
