// SPDX-License-Identifier: GPL-3.0-only
#include "../room.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori::devices;

static double energy(const std::vector<float>& audio, int from, int to) {
    double sum = 0;
    for (int i=from*2; i<to*2; ++i) {
        CHECK(std::isfinite(audio[i]));
        sum += audio[i]*audio[i];
    }
    return sum;
}

int main() {
    for (int rate : {44100,48000,96000}) {
        Room room;
        std::vector<float> x(4*rate);
        x[0] = 1;
        auto y = x;
        room.prepare({true,20,900,0,100},rate);
        room.process(x.data(), 2*rate);
        CHECK(energy(x, 0, rate*48/1000) == 0);
        const double early = energy(x, rate*48/1000, rate*25/100);
        const double late = energy(x, rate, rate*12/10);
        CHECK(early > .05 && late > 0 && late < early*1e-5);
        CHECK(std::any_of(x.begin(), x.end(), [](float v){return v < -.001;}));
        room.reset();
        for (int pos=0; pos<2*rate;) {
            const int frames = std::min(pos%233 + 1, 2*rate-pos);
            room.process(y.data()+2*pos, frames);
            pos += frames;
        }
        CHECK(x == y);
        std::cout << rate << " Hz: early/late tail " << 10*std::log10(late/early)
                  << " dB, pre-delay and partition invariance passed\n";
    }
}
