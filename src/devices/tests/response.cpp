// SPDX-License-Identifier: GPL-3.0-only
#include "../equalizer.hpp"
#include "check.hpp"
#include <cmath>
#include <iostream>

using namespace ayaori::devices;

int main() {
    for (int rate : {8000, 44100, 48000, 192000}) {
        Eq eq;
        Equalizer config;
        config.enabled = true;
        eq.prepare(config, rate);
        CHECK(!eq.active());
        auto& b = config.bands[3];
        b = {Filter::Bell, 1000, 120, 115};
        eq.prepare(config, rate);
        CHECK(std::abs(eq.responseDb(1000) - 12) < 1e-6);
        CHECK(std::abs(eq.responseDb(0)) < 1e-6);
        b = {Filter::LowShelf, 1000, -60};
        eq.prepare(config, rate);
        CHECK(std::abs(eq.responseDb(0) + 6) < 1e-6);
        CHECK(std::abs(eq.responseDb(1000) + 3) < 1e-6);
        CHECK(std::abs(eq.responseDb(rate*.5)) < 1e-6);
        b.type = Filter::HighShelf;
        eq.prepare(config, rate);
        CHECK(std::abs(eq.responseDb(rate*.5) + 6) < 1e-6);
        CHECK(std::abs(eq.responseDb(0)) < 1e-6);
        b.type = Filter::Notch;
        eq.prepare(config, rate);
        CHECK(eq.responseDb(1000) < -100);
        b.type = Filter::BandPass;
        eq.prepare(config, rate);
        CHECK(std::abs(eq.responseDb(1000)) < 1e-6);
        CHECK(eq.responseDb(0) < -100);
        b.type = Filter::LowCut;
        eq.prepare(config, rate);
        CHECK(eq.responseDb(0) < -100 && std::abs(eq.responseDb(rate*.5)) < 1e-6);
        b.type = Filter::HighCut;
        eq.prepare(config, rate);
        CHECK(eq.responseDb(rate*.5) < -100 && std::abs(eq.responseDb(0)) < 1e-6);
        for (int i=0; i<7; ++i) config.bands[i] = {Filter::Bell, 1000, 10*(i-2), 80};
        eq.prepare(config, rate);
        CHECK(std::abs(eq.responseDb(1000) - 7) < 1e-6);
        CHECK(std::abs(eq.responseDb(1000, 6) - 4) < 1e-6);
        config.enabled = false;
        eq.prepare(config, rate);
        CHECK(!eq.active() && eq.responseDb(1000) == 0);
        config.bands[2].q100 = 0;
        CHECK(!config.valid());
        std::cout << rate << " Hz: 7 filter types, 7-band sum, per-band response and bypass verified\n";
    }
}
