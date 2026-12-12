// SPDX-License-Identifier: GPL-3.0-only
#include "../factory_bank.hpp"
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

using namespace ayaori;
using namespace ayaori::devices;

static double rms(const std::vector<float>& audio, int from, int to, int channel = 0) {
    double sum = 0;
    for (int i = from; i < to; ++i) {
        double x = audio[i*2+channel];
        sum += x*x;
    }
    return std::sqrt(sum/(to-from));
}
static void checkActual(int rate) {
    constexpr int testHz = 1000;
    std::vector<float> input(2*rate);
    for (int i = 0; i < rate; ++i)
        input[2*i] = float(.05 * std::sin(2 * std::numbers::pi * i * testHz / rate));
    Equalizer c;
    c.enabled = true;
    for (auto type : {Filter::Bell, Filter::LowShelf, Filter::HighShelf, Filter::LowCut,
                      Filter::HighCut, Filter::BandPass, Filter::Notch}) {
        for (int frequency : {310, 1000, 2490}) {
            c.bands[3] = {type, frequency, 120, 110};
            Eq eq;
            eq.prepare(c, rate);
            auto out = input;
            eq.process(out.data(), rate);
            const double ratio = rms(out, rate/2, rate)/rms(input, rate/2, rate);
            const double expected = std::pow(10., eq.responseDb(testHz) / 20.);
            CHECK(std::abs(ratio - expected) < .00001);
            CHECK(rms(out, 0, rate, 1) == 0);
            eq.reset();
            auto split = input;
            for (int p = 0; p < rate;) {
                int n = std::min(p%347+1, rate-p);
                eq.process(split.data()+2*p, n);
                p += n;
            }
            CHECK(out == split);
        }
    }
    std::cout << rate << " Hz: 21 measured responses, right channel isolated, partition invariant\n";
}
int main() {
    for (int rate : {44100, 48000}) {
        checkActual(rate);
        Song s;
        s.tracks[0].clips[0].notes.push_back({s.nextId++, 0, PPQ*2, 69, 100});
        s.rack.instruments[0] = {true, SoundFont::parse(factoryBank())};
        auto apply = [&] {
            auto plan = compile(s, rate);
            std::vector<float> out(rate*2);
            Player stream(plan);
            stream.render(plan, 0, rate, out.data());
            return rms(out, rate/2, rate);
        };
        auto& eq = s.rack.bus[0].add(Equalizer{});
        auto& post = s.rack.bus[Master].add(Equalizer{});
        const double dry = apply();
        eq.enabled = true;
        eq.bands[2] = {Filter::Bell, 440, 60, 120};
        const double wet = apply();
        post.enabled = true;
        post.bands[2] = {Filter::Bell, 440, -60, 120};
        CHECK(std::abs(20*std::log10(wet / dry) - 6) < .001);
        CHECK(std::abs(20*std::log10(apply() / dry)) < .001);
        std::cout << "A4 through SF2 -> track EQ: " << 20*std::log10(wet / dry)
                  << " dB, with master EQ: " << 20*std::log10(apply() / dry) << " dB\n";
    }
}
