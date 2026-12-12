// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main() {
    for (int rate : {44100,48000,96000}) {
        Compressor c{true,-180,40,100,50,0,0};
        Comp comp;
        comp.prepare(c, rate);
        CHECK(comp.curveDb(-24) == 0 && comp.curveDb(-18) == 0 && comp.curveDb(-6) == 9);
        const float amplitude = std::pow(10.f,-.3f);
        std::vector<float> signal(rate * 2);
        for (int i=0; i<rate; ++i) {
            signal[i*2] = amplitude;
            signal[i*2+1] = amplitude / 4;
        }
        auto first = signal;
        const double gr = comp.process(signal.data(), rate);
        CHECK(std::abs(gr-9) < 1e-4);
        CHECK(std::abs(20*std::log10(signal[2*rate-2])+15) < .001);
        CHECK(signal[2*rate-2] == 4*signal[2*rate-1]);
        comp.reset();
        const int time = rate / 100;
        const double afterAttack = comp.process(first.data(),time);
        CHECK(std::abs(afterAttack-9*(1-std::exp(-1.))) < .001);
        comp.process(first.data()+2*time,rate-time);
        CHECK(signal == first);
        std::fill(signal.begin(), signal.end(), 0.f);
        comp.process(signal.data(),rate);
        CHECK(comp.process(signal.data(),128) < .001);
        c.kneeDb10 = 60;
        comp.prepare(c,rate);
        CHECK(comp.curveDb(-21) == 0 && comp.curveDb(-18) == .5625 && comp.curveDb(-15) == 2.25);
        auto s = demo();
        s.rack.bus[Master].compressor = c;
        auto plan = compile(s,rate);
        Player stream(plan);
        stream.render(plan,0,rate,signal.data());
        CHECK(stream.meters().bus[Master].reductionDb > 1);
        CHECK(stream.meters().bus[0].reductionDb == 0);
        std::cout << rate << " Hz: steady reduction " << gr << " dB, at 10 ms " << afterAttack
                  << " dB, demo master " << stream.meters().bus[Master].reductionDb << " dB\n";
    }
}
