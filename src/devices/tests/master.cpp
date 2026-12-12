// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include "../studies.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;
int main() {
    auto song = studies();
    CHECK(song.valid());
    CHECK(song.create(Tempo));
    song.automation[0].keys.back().value = 154;
    for (int rate : {44100,48000}) {
        auto plan = compile(song,rate);
        Player stream(plan);
        std::vector<float> a(2*plan.frames), b(a.size());
        stream.render(plan,0,plan.frames,a.data());
        const auto bus = stream.meters().bus[Master];
        CHECK(bus.reductionDb > .1 && bus.left > .1 && bus.right > .1);
        CHECK(bus.limitDb < 1.f);
        double energy = 0;
        for (auto v : a) {
            CHECK(std::isfinite(v) && std::abs(v) <= std::pow(10.f,-.05f));
            energy += v*v;
        }
        for (int pos = 0; pos < plan.frames;) {
            const int count = std::min(plan.frames-pos, 1 + (pos % 487));
            stream.render(plan,pos,count,b.data()+2*pos);
            pos += count;
        }
        CHECK(a == b);
        auto stress = song;
        stress.rack.bus[Master].insert(0,Utility{true,false,120,0,128});
        stress.rack.bus[Master].firstOf<Limiter>().inputDb10 = 120;
        auto loud = compile(stress,rate);
        Player guard(loud);
        guard.render(loud,0,rate,b.data());
        const auto meter = guard.meters().bus[Master];
        CHECK(meter.limitDb > 6 && std::abs(20*std::log10(std::max(meter.left,meter.right))+1) < .001);
        CHECK(meter.reductionDb > 1);
        std::cout << rate << " Hz: edited demo " << 10*std::log10(energy/a.size()) << " dBFS RMS, "
                  << 20*std::log10(std::max(bus.left,bus.right)) << " dBFS peak; linked compressor "
                  << bus.reductionDb << " dB GR; overload test limiter " << meter.limitDb << " dB GR\n";
    }
}
