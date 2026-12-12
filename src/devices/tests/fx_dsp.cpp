// SPDX-License-Identifier: GPL-3.0-only
#include "../fx_dsp.hpp"
#include "check.hpp"
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static std::vector<float> impulse(const FxBus& b, int rate, int chunk=7777) {
    std::vector<float> a(2*rate);
    a[0]=1; a[1]=-.25f;
    FxChain chain;
    chain.prepare(b,rate);
    ClockMap clock{120,rate,{}};
    BusMeter meters;
    for (int pos=0;pos<rate;pos+=chunk) {
        int n=std::min(chunk,rate-pos);
        chain.process(clock,pos,n,a.data()+2*pos,meters);
    }
    for (int i=0;i<b.count;++i) CHECK(meters.find(b.entries[i].id));
    return a;
}

int main() {
    for (int rate:{44100,48000}) {
        FxBus bus;
        const auto first=bus.append(Delay{true,false,false,70,720,0,100,0});
        const auto second=bus.append(Delay{true,false,false,130,720,0,100,0});
        auto a=impulse(bus,rate);
        for (int i=0;i<rate;++i) {
            CHECK(a[2*i]==(i==rate/5?1.f:0));
            CHECK(a[2*i+1]==(i==rate/5?-.25f:0));
        }
        CHECK(a==impulse(bus,rate,73));
        bus.find(second)->power(false);
        CHECK(impulse(bus,rate)[2*(rate*7/100)]==1);
        CHECK(bus.remove(first));
        bus.find(second)->power(true);
        CHECK(impulse(bus,rate)[2*(rate*13/100)]==1);
        FxBus order;
        order.append(Utility{true,false,120});
        auto guard=order.append(Limiter{true,0,-60});
        auto one=impulse(order,rate);
        CHECK(order.move(guard,0));
        auto two=impulse(order,rate);
        CHECK(std::abs(one[0]-std::pow(10.,-.3))<1e-6);
        CHECK(std::abs(two[0]-std::pow(10.,.3))<1e-6);
        std::cout << rate << " Hz: serial L/R delays 70+130 ms, 73-frame split exact. Trim/limiter "
                  << one[0] << " vs limiter/trim " << two[0] << "\n";
    }
}
