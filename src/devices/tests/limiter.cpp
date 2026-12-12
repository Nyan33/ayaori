// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>

using namespace ayaori;
using namespace ayaori::devices;
int main() {
    for (int rate : {8000,44100,48000,192000}) {
        Guard guard;
        Limiter c{true,0,-10,50};
        guard.prepare(c, rate);
        float input[]{2,-1,.1f,0};
        const double gr = guard.process(input,2);
        CHECK(std::abs(gr-7.0206) < .001);
        CHECK(std::abs(20*std::log10(input[0])+1) < .001);
        CHECK(input[0] == -2*input[1]);
        CHECK(input[2] > 0 && input[2] < .05f);
        std::vector<float> x(rate*2, .1f);
        guard.process(x.data(), rate);
        CHECK(std::abs(x.back()-.1f)<1e-6);
        float bad[]{std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()};
        guard.process(bad, 1);
        CHECK(bad[0] == 0 && bad[1] == 0);
        std::mt19937 rng(358);
        std::uniform_real_distribution<float> random(-20,20);
        for (auto& v : x) v = random(rng);
        const auto untouched = x;
        const float max = std::pow(10.f,-.05f);
        guard.reset();
        guard.process(x.data(),rate);
        for (auto v : x) CHECK(std::abs(v) <= max);
        auto y = untouched;
        guard.reset();
        for (int pos = 0; pos < rate;) {
            int n = std::min(1 + pos%237, rate-pos);
            guard.process(y.data()+2*pos,n);
            pos += n;
        }
        CHECK(x == y);
        c.enabled = false;
        guard.prepare(c,rate);
        x = untouched;
        CHECK(guard.process(x.data(), rate) == 0 && x == untouched);
        std::cout << rate << " Hz: +6.0206 dBFS transient -> " << gr
                  << " dB reduction; max -1 dBFS; recovered, fuzz and bypass passed\n";
    }
}
