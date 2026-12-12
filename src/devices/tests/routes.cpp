// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace ayaori;

static void check(bool result) {
    if (!result) throw std::runtime_error("Device route mismatch");
}

int main() {
    auto song = demo();
    check(song.create(Tempo) && song.create({Param::Gain, 3}));
    song.automation[0].keys.back().value = 138;
    song.automation[1].keys.front().value = 0;
    for (int rate : {44100, 48000}) {
        auto plan = compile(song, rate);
        devices::Player player(plan);
        std::vector<float> legacy(plan.frames * 2), routed(legacy.size());
        render(plan, 0, plan.frames, legacy.data());
        // Summing a track into a scratch bus may change the last bit when
        // several notes coincide. Preserve all original samples on bypass.
        for (int p = 0; p < plan.frames;) {
            const int n = std::min(plan.frames - p, p % 497 + 1);
            player.render(plan, p, n, routed.data() + p * 2);
            p += n;
        }
        check(routed == legacy);
        player.render(plan, plan.frames - 113, 512, routed.data(), true);
        check(std::equal(routed.begin(), routed.begin() + 226, legacy.end() - 226));
        check(std::equal(routed.begin() + 226, routed.begin() + 1024, legacy.begin()));
        player.render(plan, plan.frames, 512, routed.data());
        check(std::all_of(routed.begin(), routed.begin() + 1024, [](float x){ return x == 0; }));
        check(player.meters().bus[devices::Master].left == 0);
        player.render(plan, 0, 512, routed.data());
        check(player.meters().bus[devices::Master].left > .1f);
        renderTrack(plan, 1, 0, 512, routed.data());
        check(*std::max_element(routed.begin(), routed.begin() + 1024) > .1f);
        renderTrack(plan, -1, 0, 512, routed.data());
        check(std::all_of(routed.begin(), routed.begin() + 1024, [](float x){ return x == 0; }));
    }
    std::cout << "Bypass is bit identical, track isolation, meter, seek and loop passed\n";
}
