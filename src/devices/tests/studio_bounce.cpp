// SPDX-License-Identifier: GPL-3.0-only
#include "../../../export.hpp"
#include "../player.hpp"
#include <cmath>
#include <tuple>
#include "../../../project.hpp"
#include "check.hpp"
#include <fstream>
#include <iostream>

using namespace ayaori;
namespace fs=std::filesystem;
static std::string bounce(const Song& s, ExportSpec spec) {
    auto path="studio-bounce.wav";
    exportSong(s,path,spec);
    std::ifstream in(path,std::ios::binary);
    CHECK(in);
    std::string data{std::istreambuf_iterator<char>(in),{}};
    return data.substr(spec.encoding==Encoding::Float32?58:44);
}
int main() {
    // The full geometric gain of one new delay is <= 1, including its
    // feedback taps. Repeating the preset must not drive the demo into clip.
    auto stacked=demo();
    for (int i=0;i<devices::MaxFx;++i) {
        auto& f=stacked.rack.bus[devices::Master];
        const int id=f.append(devices::Fx::Delay);
        const auto& d=f.get<devices::Delay>(id);
        CHECK((100-d.dry)*(100-d.feedback)>=d.wet*100);
        if (i!=9 && i!=devices::MaxFx-1)continue;
        devices::Stream render(stacked);
        std::array<float,1024> buf{};
        float peak=0;
        for(int p=0;p<render.plan.frames;p+=512) {
            render.render(p,512,buf.data());
            for(float x:buf)peak=std::max(peak,std::abs(x));
        }
        CHECK(peak>.05f && peak<1.f);
        std::cout << i+1 << " fresh master delays: peak " << peak << " FS\n";
    }
    auto s=readSong("studio-v3.ayaori");
    s.rack=readSong("rack-v6.ayaori").rack;
    auto& fx=s.rack.bus[1];
    CHECK(fx.count==10 && !fx.find(7)->enabled() && fx.find(8)->mix==30);
    auto dry=s; dry.rack.bus[1]={};
    auto preMaster=s; preMaster.rack.bus[devices::Master]={}; preMaster.master=100;
    for (auto [enc,rate,stride]:{std::tuple{Encoding::Pcm16,48000,4}, {Encoding::Pcm24,44100,6}, {Encoding::Float32,96000,8}}) {
        const auto plan=compile(s,rate);
        ExportSpec spec{enc,Bus::Bass,rate,2,0,9*PPQ};
        auto whole=bounce(s,spec);
        CHECK(whole.size()==size_t(plan.clock.frame(spec.end))*stride);
        spec.first=3*PPQ+Step;
        auto bass=bounce(s,spec);
        CHECK(bass==whole.substr(size_t(stride)*plan.clock.frame(spec.first)));
        CHECK(bass!=bounce(dry,spec));
        CHECK(bass==bounce(preMaster,spec)); // post-track FX, never post master
        spec.source=Bus::Mix;
        auto mix=bounce(s,spec);
        CHECK(mix!=bass && mix!=bounce(preMaster,spec));
        spec.first=0;
        CHECK(mix==bounce(s,spec).substr(size_t(stride)*plan.clock.frame(3*PPQ+Step)));
        std::cout << rate << " Hz: master, individual wet stem, partial export = full slice, including pre-roll\n";
    }
    ExportMonitor monitor;
    monitor.cancel.store(true);
    reject([&]{exportSong(s,"cancelled-studio-bounce.wav",{},&monitor);});
    CHECK(!fs::exists("cancelled-studio-bounce.wav"));
}
