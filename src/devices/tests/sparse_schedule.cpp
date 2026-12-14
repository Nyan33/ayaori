// SPDX-License-Identifier: GPL-3.0-only
#include "../transport.hpp"
#include "../factory_bank.hpp"
#include "check.hpp"
#include "watch_heap.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
constexpr int bar=4*PPQ;
Song score(int first) {
    auto s=Song::blank(99);
    CHECK(s.activate(1));
    auto& t=s.tracks[1];
    t.clips[0].notes.push_back({s.nextId++,0,PPQ,48,100});
    t.clips[0].notes.push_back({s.nextId++,PPQ,PPQ,52,98});
    t.placements[0]={bar,bar,first};
    auto& instrument=s.rack.instruments[1];
    instrument.enabled=true;
    instrument.kinu=KinuPresets.back().patch;
    s.rack.bus[1].add(Delay{true,true,false,120,Step,100,24,16});
    CHECK(s.create(Tempo));
    s.automation.back().keys.back().value=164;
    CHECK(s.create({Param::Gain,2}));
    s.automation.back().keys.back().value=50;
    CHECK(s.create({Param::Mute,2}));
    CHECK(s.create({Param::Macro1,2}));
    s.automation.back().keys.back().value=98;
    s.cycle={first,first+Step};
    CHECK(s.valid());
    return s;
}
void resetCounts() {
    allocations=frees=0;
    allocatedBytes=0;
}
std::size_t profile(const Song& s,int rate) {
    // Measured scope is build of the immutable plan, including all temporary
    // C++ heap requests. This is neither PCM file size nor peak process RSS.
    std::array<double,31> times;
    std::size_t total=0;
    for(auto& elapsed:times) {
        resetCounts();
        const auto start=std::chrono::steady_clock::now();
        watching=true;
        const auto p=compile(s,rate);
        watching=false;
        elapsed=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
        CHECK(p.events.size()==4 && p.tones.size()==2);
        CHECK(p.clock.boundaries.size()==1 && p.gains[1].gain.size()==2 && p.gains[1].mute.size()==2);
        CHECK(p.controls[1][KinuTargets.size()].keys.size()==2);
        CHECK(p.tones[0].first==p.clock.frame(s.cycle.first));
        CHECK(p.clock.tick(p.tones[0].first)==s.cycle.first);
        total=std::max(total,allocatedBytes);
    }
    std::sort(times.begin(),times.end());
    std::cout << rate << " Hz, bar " << 1+s.cycle.first/bar << ": " << total
              << " cumulative C++ heap bytes, " << allocations << " requests, "
              << times[times.size()/2] << " us median compile (31 runs)\n";
    return total;
}
void callback(const Song& s,int rate) {
    const auto clock=timeline(s,rate);
    const int first=clock.frame(s.cycle.first);
    Transport out(rate);
    out.publish(s);
    out.setLoop(false);
    out.play();
    std::array<float,1024> block{};
    double peak=0;
    resetCounts();
    watching=true;
    out.render(block.data(),128);
    out.jump(s.cycle.first);
    out.render(block.data(),511);
    for(auto v:block)peak=std::max(peak,std::abs(double(v)));
    const int reached=out.tick();
    out.setLoop(true);
    int position=511;
    for(int n:{1,13,64,127,256,512})for(int i=0;i<8;++i) {
        out.render(block.data(),n);
        position+=n;
    }
    watching=false;
    CHECK(!allocations && !frees && peak>.0001 && reached==clock.tick(first+511));
    const auto span=clock.frame(s.cycle.end)-first;
    CHECK(out.tick()==clock.tick(first+position%span));
    out.publish(s);
    resetCounts();
    watching=true;
    out.render(block.data(),128);
    out.jump(s.cycle.first+Step/2);
    out.render(block.data(),512);
    watching=false;
    CHECK(!allocations && !frees);
    CHECK(out.tick()==clock.tick(clock.frame(s.cycle.first+Step/2)+512));
}
void denseRepeats() {
    auto s=Song::blank();
    CHECK(s.activate(1));
    auto& t=s.tracks[1];
    // Reverse-ordered attacks, long sustain, and 5 notes/repeat so the
    // index's groups cut right through the phrase.
    for(int i:{3,0,2,1,0}) {
        const int id=s.nextId++;
        t.clips[0].notes.push_back({id,i*Step,PPQ-i*Step,50+id,96});
    }
    t.placements[0]={PPQ,MaxSongTicks};
    for(int rate:{44100,48000}) {
        const auto p=compile(s,rate);
        CHECK(p.tones.size()==5*(MaxSongTicks/PPQ));
        CHECK(p.index[1].groups.size()==p.tones.size()/Plan::TrackIndex::Width);
        std::array<float,1024> early{},late{},tap{};
        for(int repeat:{6,2041,MaxSongTicks/PPQ-1})for(int offset=0;offset<4*Step;offset+=31) {
            const int near=p.clock.frame(offset),far=p.clock.frame(repeat*PPQ+offset);
            const auto group=p.voices(1,far,far+512);
            CHECK(!group.empty() && group.size()<=2*Plan::TrackIndex::Width);
            resetCounts();
            watching=true;
            render(p,near,512,early.data());
            render(p,far,512,late.data());
            renderTrack(p,1,far,512,tap.data());
            watching=false;
            CHECK(early==late && late==tap && !allocations && !frees);
            CHECK(std::any_of(late.begin(),late.end(),[](float v){return v!=0;}));
        }
    }
    std::cout << "40,960 attacks: far 512-frame pull visited <=64 candidates, exact repeat and tap\n";
}
void costs() {
    auto s=Song::blank();
    const auto bank=SoundFont::parse(factoryBank());
    for(int t=0;t<MaxTracks;++t) {
        CHECK(s.activate(t));
        auto& row=s.tracks[t];
        row.placements[0]={Step,MaxSongTicks};
        row.clips[0].notes.push_back({s.nextId++,0,Step,60,100});
        if(t%2)s.rack.instruments[t]={true,bank,0,0};
        else {
            auto& instrument=s.rack.instruments[t];
            instrument.enabled=true;
            instrument.kinu=KinuPresets.back().patch;
        }
    }
    // Sixteenths on 16 tracks still reach the last supported address.
    CHECK(s.withinRenderBudget() && s.valid());
    for(auto& row:s.tracks) {
        for(int i=1;i<12;++i)row.clips[0].notes.push_back({s.nextId++,0,Step,60+i,100});
    }
    resetCounts();
    watching=true;
    const bool huge=s.withinRenderBudget();
    watching=false;
    CHECK(!huge && !allocations && !frees && !s.valid());
    reject([&]{(void)compile(s);});
    for(auto& row:s.tracks)row.placements[0].length=SongTicks;
    CHECK(s.valid()); // Even maximal old-format chord density still fits.
    for(auto& row:s.tracks) {
        row.placements[0].first=MaxSongTicks-SongTicks;
        CHECK(s.withinRenderBudget());
    }
    CHECK(s.valid());
    std::cout << "Density preflight without expansion: 16 full sixteenth lanes fit, 6.29M layered attacks refused\n";
}
}
int main() {
    costs();
    denseRepeats();
    for(int rate:{44100,48000}) {
        std::size_t early=0;
        for(int number:{1,129,512,1901,2048}) {
            const auto s=score((number-1)*bar);
            const auto total=profile(s,rate);
            if(!early)early=total;
            // Do not turn variable wall time on a busy CI runner into a
            // flaky test. Structure counts and cumulative bytes are the gate.
            CHECK(total>0 && total<=early+4096 && total<1024*1024);
            callback(s,rate);
        }
    }
    std::cout << "Transport::render: seek, loop, live swap and playback without C++ allocation or free\n";
}
