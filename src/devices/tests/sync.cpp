// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main() {
    Song s;
    CHECK(s.create(Tempo));
    s.automation.back().keys = {{0,90,false}, {PPQ*3,180,true},
                                {PPQ*5,120,false}, {SongTicks,96,false}};
    CHECK(s.valid());
    for (int rate : {44100,48000}) {
        auto clock = timeline(s,rate);
        for (int ticks : {320,480,720,960,1920,3840}) {
            for (int origin : {0, PPQ*2, PPQ*4+Step*3}) {
                int start = clock.frame(origin), end = clock.frame(origin+ticks);
                int count = end+1024;
                Echo e;
                e.prepare(Delay{true,true,false,100,ticks,0,100,0}, rate);
                std::vector<float> x(count*2), y;
                x[2*start] = 1;
                y = x;
                e.process(clock,0,count,x.data());
                int peak = int(std::max_element(x.begin(),x.end()) - x.begin()) / 2;
                CHECK(peak == end && x[2*end] == 1 && x[2*end+1] == 0);
                e.reset();
                for (int pos = 0; pos < count;) {
                    int n = std::min(count-pos, 1 + (pos % 379));
                    e.process(clock,pos,n,y.data()+2*pos);
                    pos += n;
                }
                CHECK(x == y);
                if (ticks == 960)
                    std::cout << rate << " Hz: beat echo " << origin << " -> " << origin+ticks
                              << " = " << end-start << " frames, exact across cuts and ramps\n";
            }
        }
        auto song = demo();
        song.rack.bus[Master].delay = Delay{true,true,false,100,PPQ,0,100,0};
        const auto plan = compile(song,rate);
        Player stream(plan);
        const int time = rate / 2;
        std::vector<float> dry(2*time), wet(4*time+256);
        render(plan,0,time,dry.data());
        stream.render(plan,0,time*2,wet.data());
        CHECK(std::all_of(wet.begin(),wet.begin()+2*time,[](float a){return a == 0;}));
        CHECK(std::equal(dry.begin(),dry.end(),wet.begin()+2*time));
        stream.render(plan,100,128,wet.data());
        CHECK(std::all_of(wet.begin(),wet.begin()+256,[](float a){return a == 0;}));
        stream.render(plan,plan.frames-2*time,2*time+128,wet.data(),true);
        CHECK(std::all_of(wet.begin()+4*time,wet.end(),[](float a){return a == 0;}));
    }
}
