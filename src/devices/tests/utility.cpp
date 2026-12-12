// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include "check.hpp"
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main() {
    Trim trim;
    float stereo[]{.5f,-.5f,.5f,.5f,1.f,0.f};
    Utility u{true,true};
    trim.prepare(u);
    trim.process(stereo,3);
    CHECK(stereo[0] == 0 && stereo[1] == 0);
    CHECK(stereo[2] == .5f && stereo[3] == .5f);
    CHECK(stereo[4] == .5f && stereo[5] == .5f);
    u = {true,false,0,0,200};
    trim.prepare(u);
    float wide[]{1,0};
    trim.process(wide,1);
    CHECK(wide[0] == 1.5f && wide[1] == -.5f);
    u = {true,false,-60,-100};
    trim.prepare(u);
    trim.process(stereo,3);
    CHECK(std::abs(20*std::log10(stereo[2]/.5)+6)<1e-5 && stereo[3] == 0);
    auto s = demo();
    s.rack.bus[0].add(Utility{true,false,0,100});
    s.rack.bus[Master].add(Utility{true,true});
    auto plan = compile(s);
    Player p(plan);
    float test[1024]{};
    p.render(plan,0,512,test);
    CHECK(p.meters().bus[0].left == 0 && p.meters().bus[0].right > 0);
    for (int i=0; i<1024; i+=2) CHECK(std::abs(test[i]-test[i+1]) < 1e-6);
    s.rack.bus[0].firstOf<Utility>().width = 201;
    CHECK(!s.valid());
    std::cout << "Mono cancellation and sum, width, -6 dB gain, balance, track and master verified\n";
}
