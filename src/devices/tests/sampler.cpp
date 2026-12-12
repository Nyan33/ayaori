// SPDX-License-Identifier: GPL-3.0-only
#include "../factory_bank.hpp"
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static double crossingFrequency(const std::vector<float>& audio, int rate) {
    double first = 0, last = 0;
    int count = 0;
    for (int i = rate / 20; i < rate * 2 / 5; ++i) {
        double a = audio[2*i], b = audio[2*i+2];
        if (a <= 0 && b > 0) {
            last = i - a / (b - a);
            if (!count++) first = last;
        }
    }
    CHECK(count > 20);
    return rate * (count - 1.) / (last - first);
}
static double peak(const std::vector<float>& samples, int from, int to) {
    double result = 0;
    for (int i = from*2; i < to*2; ++i) {
        CHECK(std::isfinite(samples[i]));
        result = std::max(result, std::abs(double(samples[i])));
    }
    return result;
}
int main(int argc, char** argv) {
    const auto bank = SoundFont::parse(factoryBank());
    for (int rate : {44100, 48000}) {
        for (int pitch : {60,69,81}) {
            Song s;
            s.rack.instruments[2] = {true, bank, 0, 0};
            s.tracks[2].clips[0].notes.push_back({s.nextId++, 0, PPQ, pitch, 127});
            auto plan = compile(s, rate);
            Player stream(plan);
            std::vector<float> out(rate*2), other(rate*2);
            stream.render(plan, 0, rate, out.data());
            const double frequency = crossingFrequency(out, rate);
            CHECK(std::abs(frequency - 440 * std::exp2((pitch-69)/12.)) < .01);
            CHECK(peak(out, 0, rate/2) > .15 && peak(out, 0, rate/2) < .21);
            CHECK(peak(out, rate/2, rate/2+rate/50) > .04);
            CHECK(peak(out, 5*rate/8+1, rate) == 0);
            std::cout << rate << " Hz: MIDI " << pitch << " = " << frequency
                      << " Hz; peak " << peak(out, 0, rate) << "; release to silence\n";
            for (int p = 0; p < rate;) {
                int n = std::min(p%237+1, rate-p);
                stream.render(plan, p, n, other.data()+2*p);
                p += n;
            }
            CHECK(out == other);
            stream.render(plan, rate/4, 313, other.data());
            CHECK(std::equal(other.begin(), other.begin()+626, out.begin()+2*(rate/4)));
            auto& instrument = s.rack.instruments[2];
            instrument.bank = 1;
            CHECK(!s.valid());
            instrument.program = 7;
            auto glassPlan = compile(s, rate);
            Player(glassPlan).render(glassPlan, 0, rate, other.data());
            CHECK(out != other && peak(other, rate/4, rate/2) > .03);
            CHECK(s.create({Param::Mute, 3}));
            s.automation.back().keys.insert(s.automation.back().keys.begin()+1, {PPQ/2,1,true});
            auto mutedPlan = compile(s, rate);
            Player(mutedPlan).render(mutedPlan, 0, rate, other.data());
            CHECK(peak(other, 0, rate/4) > .05 && peak(other, rate/4, rate) == 0);
        }
    }
    if (argc > 1) {
        auto font = SoundFont::load(argv[1]);
        Song s;
        s.tracks[2].clips[0].notes.push_back({s.nextId++, 0, PPQ, 60, 110});
        std::vector<float> out(Rate * 2);
        int audible = 0;
        for (auto& p : font->presets()) {
            s.rack.instruments[2] = {true, font, p.bank, p.program};
            auto plan = compile(s);
            Player(plan).render(plan, 0, Rate, out.data());
            if (peak(out, 0, Rate) > .00001) ++audible;
        }
        std::cout << font->name() << ": C4 produced signal in " << audible << "/"
                  << font->presets().size() << " patches\n";
        CHECK(audible > 0);
    }
}
