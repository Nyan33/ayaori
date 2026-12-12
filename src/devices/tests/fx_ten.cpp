// SPDX-License-Identifier: GPL-3.0-only
#include "../fx_dsp.hpp"
#include "check.hpp"
#include <iostream>
#include <cmath>

using namespace ayaori;
using namespace ayaori::devices;

static void verify(const FxBus& b,int rate,int firstMs,int secondMs=0) {
    std::vector<float> audio(rate/2);
    audio[0]=1; audio[1]=-.5f;
    FxChain chain;
    chain.prepare(b,rate);
    BusMeter meter;
    for (int i=0;i<rate/4;) {
        const int n=std::min(rate/4-i,1+i%437);
        chain.process({120,rate,{}},i,n,audio.data()+i*2,meter);
        i+=n;
    }
    const int first=rate*firstMs/1000, second=rate*secondMs/1000;
    for(int i=0;i<rate/4;++i) {
        const float expect=i==first ? (secondMs?.7f:1.f) : (secondMs && i==second ? .3f : 0.f);
        CHECK(std::abs(audio[2*i]-expect)<.00001f);
        CHECK(std::abs(audio[2*i+1]+expect*.5f)<.00001f);
    }
    for(int i=0;i<b.count;++i) {
        auto* level=meter.find(b.entries[i].id);
        CHECK(level && level->left>=.6999 && level->right>=.3499);
    }
}

int main() {
    FxBus bus;
    for(int i=0;i<10;++i) CHECK(bus.append(Delay{true,false,false,10,720,0,100,0})==i+1);
    for (int rate : {44100,48000,96000}) {
        verify(bus,rate,100);
        for (int id=1;id<=10;++id) {
            FxBus step=bus;
            step.get<Delay>(id).ms=20;
            verify(step,rate,110);
            step.find(id)->power(false);
            verify(step,rate,90);
        }
        FxBus modified=bus;
        modified.find(3)->power(false);
        modified.find(6)->mix=30;
        verify(modified,rate,80,90);
        modified.get<Delay>(4).ms=20;
        modified.get<Delay>(6).ms=30;
        CHECK(modified.move(6,0));
        verify(modified,rate,90,120);
        std::cout << rate << " Hz: ten live inserts, each +10 ms / individually bypassed. "
                     "Two edits + reorder + bypass #3 + 30% #6: 70% at 90 ms, 30% at 120 ms\n";
    }
    FxBus abuse;
    for (int i=0;i<MaxFx;++i) CHECK(abuse.append(Utility{true,false,120,0,200}));
    CHECK(!abuse.append(Fx::Delay));
    FxChain chain;
    chain.prepare(abuse,48000);
    BusMeter meter;
    float audio[]{.5f,-.5f};
    chain.process({120,48000,{}},0,1,audio,meter);
    CHECK(audio[0]==1.e12f && audio[1]==-1.e12f);
}
