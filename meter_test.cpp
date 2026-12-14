// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include <stdexcept>
#include <climits>
#include <cstdio>

using namespace ayaori;
static void check(bool valid){if(!valid)throw std::runtime_error("Time signature map");}
int main(){
    auto song=readSong("v2.ayaori");
    auto original=compile(song);
    auto& m=song.meter;
    check(m.position(ClipTicks)==Position{5,1,0});
    check(m.set({ClipTicks,3,4})&&m.position(ClipTicks+3*PPQ)==Position{6,1,0});
    check(m.set({0,5,8}) && m.set({13*Step,7,16}) && m.set({17*PPQ,2,2}));
    check(m.position(13*Step)==Position{3,1,0});
    check(m.tick({2,2,Step})==-1 && m.tick({1,1,PPQ/2})==-1);
    check(m.tick({INT_MAX,1,0})==-1 && m.tick({1,0,0})==-1);
    for(int t=0;t<=SongTicks;++t)check(m.tick(m.position(t))==t);
    auto prior=m;
    for(auto invalid:{Signature{1,4,4},Signature{MaxSongTicks,4,4},Signature{Step,0,4},
                      Signature{0,4,3},Signature{Step,1,32},Signature{0,33,1}})
        check(!m.set(invalid)&&m==prior);
    check(!m.erase(0) && !m.erase(Step));
    auto plan=compile(song);
    check(plan.frames==original.frames && plan.clock.boundaries==original.clock.boundaries);
    std::vector<float> a(plan.frames*2),b(a.size());
    render(original,0,original.frames,a.data());render(plan,0,plan.frames,b.data());check(a==b);
    int version=0;check(decode(encode(song),&version)==song && version==3);
    check(m.erase(13*Step)&&m.valid());
    std::puts("Meter: all 30,721 positions invert, partial bars, 5/8, 7/16, 3/4, 2/2; identical render");
}
