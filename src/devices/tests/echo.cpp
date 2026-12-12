// SPDX-License-Identifier: GPL-3.0-only
#include "../delay.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;
int main() {
    for (int rate : {44100, 48000, 96000}) {
        ClockMap clock{120, rate, {}};
        Echo echo;
        Delay d;
        d.enabled = true;
        d.sync = false;
        d.ms = 100;
        d.feedback = 50;
        d.wet = 40;
        d.dry = 70;
        const int time = rate / 10;
        std::vector<float> x(8*time);
        x[0] = 1;
        echo.prepare(d, rate);
        echo.process(clock, 0, time*4, x.data());
        CHECK(std::abs(x[0]-.7) < 1e-6);
        for (int i = 1; i < time*4; ++i) {
            const double expected = i % time ? 0 : .4 * std::pow(.5,i/time-1);
            CHECK(std::abs(x[2*i]-expected) < 1e-6 && x[2*i+1] == 0);
        }
        d.pingPong = true;
        d.dry = 0;
        d.wet = 100;
        echo.prepare(d,rate);
        std::fill(x.begin(), x.end(), 0.f);
        x[0] = x[1] = 1;
        for (int pos = 0; pos < time*4;) {
            const int n = std::min(4*time-pos, pos%451+1);
            echo.process(clock, pos, n, x.data()+pos*2);
            pos += n;
        }
        CHECK(x[0] == 0 && x[1] == 0);
        CHECK(x[2*time] == 1 && x[2*time+1] == 0);
        CHECK(x[4*time] == 0 && x[4*time+1] == .5f);
        CHECK(x[6*time] == .25f && x[6*time+1] == 0);
        echo.reset();
        std::fill(x.begin(), x.end(), 0.f);
        echo.process(clock, 0, 4*time, x.data());
        CHECK(std::all_of(x.begin(), x.end(), [](float v){return v == 0;}));
        d.feedback = 96;
        CHECK(!d.valid());
        std::cout << rate << " Hz: wet/dry, 100 ms, L1 -> R0.5 -> L0.25, seek reset passed\n";
    }
    Delay d{true,false,false,1,720,0,100,0};
    Echo echo;
    echo.prepare(d,44100);
    float x[128]{1};
    echo.process({120,44100,{}},0,64,x);
    CHECK(std::abs(x[88]-.9) < 1e-6 && std::abs(x[90]-.1) < 1e-6);
}
