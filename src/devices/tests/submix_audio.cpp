// SPDX-License-Identifier: GPL-3.0-only
#include "../../../export.hpp"
#include "../../../project.hpp"
#include "../transport.hpp"
#include "check.hpp"
#include "watch_heap.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
constexpr int sub=FirstBus, aux=FirstBus+1;
using Audio=std::vector<float>;
Song twoSources() {
    auto s=Song::blank(125);
    s.minimumTicks=0;
    for(int t:{0,1}) {
        CHECK(s.activate(t));
        auto& row=s.tracks[t];
        row.generator=2-t;
        row.name=t?"Vocals":"Instrumental";
        row.placements[0]={PPQ,PPQ};
        row.clips[0].notes.push_back({s.nextId++,0,PPQ,t?45:62,120});
    }
    s.rack.routing.groups[0]={"Pre-Master",100,false,true};
    for(int t:{0,1})CHECK(s.rack.routing.connect(t,sub,true));
    return s;
}
Audio capture(const Song& s,int rate=Rate,int block=113) {
    Stream stream(s,rate);
    Audio result(2*stream.plan.frames);
    watching=true;
    for(int i=0;i<stream.plan.frames;i+=block)
        stream.render(i,std::min(block,stream.plan.frames-i),result.data()+i*2);
    watching=false;
    CHECK(!allocations && !frees);
    return result;
}
bool silent(const Audio& pcm) {return std::all_of(pcm.begin(),pcm.end(),[](float v){return v==0;});}
void compareFile(const Song& s,const Audio& expected,int rate) {
    namespace fs=std::filesystem;
    const auto folder=fs::temp_directory_path()/("ayaori-routes-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(folder));
    const auto session=folder/"mix.ayaori";
    const auto wave=folder/"mix.wav";
    saveSong(s,session);
    auto copy=readSong(session);
    CHECK(copy==s && capture(copy,rate,503)==expected);
    exportSong(copy,wave,{Encoding::Pcm16,Bus::Mix,rate});
    std::ifstream input(wave,std::ios::binary);
    input.seekg(44);
    for(auto sample:expected) {
        const int lo=input.get(),hi=input.get();
        CHECK(lo>=0 && hi>=0 && int16_t(lo|(hi<<8))==quantize(sample));
    }
    CHECK(input.peek()==EOF);
    input.close();fs::remove(wave);fs::remove(session);fs::remove(folder);
}
void floorAndCeiling(int rate) {
    auto s=twoSources();
    auto& graph=s.rack.routing;
    const auto unity=capture(s,rate);
    CHECK(!silent(unity));
    graph.masterPan=100;
    const auto right=capture(s,rate);
    const auto cue=Cue(s,0,66,100,rate).audio;
    CHECK(!silent(cue));
    for(size_t i=0;i<cue.size();i+=2)CHECK(!cue[i]);
    graph.masterPan=50;
    graph.groups.front().pan=0;
    const auto left=capture(s,rate);
    for(size_t i=0;i<unity.size();i+=2) {
        CHECK(!right[i] && right[i+1]==unity[i+1]);
        CHECK(!left[i+1] && left[i]==unity[i]);
    }
    graph.groups.front().pan=50;
    graph.groups.front().gain=50;
    const auto half=capture(s,rate);
    for(size_t i=0;i<unity.size();++i)CHECK(half[i]==.5f*unity[i]);
    graph.groups.front().mute=true;CHECK(silent(capture(s,rate)));
    graph.groups.front().mute=false;
    const int key=s.rack.bus[sub].append(Utility{true,false,60});
    const auto boosted=capture(s,rate);CHECK(boosted!=half);
    const int last=s.rack.bus[Master].append(Limiter{true,90,-180});
    const auto full=capture(s,rate);CHECK(full!=boosted && !silent(full));
    for(auto sample:full)CHECK(std::abs(sample)<=.126f);
    compareFile(s,full,rate);
    CHECK(graph.connect(0,sub));
    const auto solo=capture(s,rate);
    CHECK(solo!=full && !silent(solo));
    auto reference=s;CHECK(reference.removeTrack(0));
    CHECK(solo==capture(reference,rate));
    compareFile(s,solo,rate);
    CHECK(graph.connect(1,sub));
    CHECK(silent(capture(s,rate)));
    CHECK(silent(Cue(s,0,66,100,rate).audio));
    CHECK(graph.connect(0,sub));
    CHECK(!silent(Cue(s,0,66,100,rate).audio));
    Stream stream(s,rate);
    Audio out(8192),dest(out.size());
    stream.player.render(stream.plan,0,4096,out.data(),false,{}, {dest.data()});
    const auto& meters=stream.player.meters().bus;
    CHECK(meters[sub].find(key)->left>0 && meters[Master].find(last)->left>0);
    CHECK(!silent(dest) && dest!=out && meters[sub].left>0);
    std::cout<<rate<<" Hz: Pre-Master FX, fader, mute, isolation, cue, Master limiter, save + two exact PCM16 exports\n";
}
void multiroute(int rate) {
    auto s=twoSources();
    auto& graph=s.rack.routing;
    // Reverse the numeric dependency order. A direct path must arrive at
    // the same frame as the same voice carried by two parallel sends.
    graph.groups[1]={"Aux",50};
    CHECK(graph.connect(0,aux,true) && graph.connect(aux,sub,true));
    CHECK(graph.connect(0,Master) && graph.connect(0,sub));
    const auto expected=capture(s,rate,191);
    for(int t:{aux,aux,sub,Master}) {
        auto& fx=s.rack.bus[t];
        const int id=fx.append(Fx::Neptunia);
        fx.find(id)->mix=0;
    }
    auto p=compile(s,rate);
    Player player(p);
    const int latency=4*neptuniaLatency(rate);
    CHECK(player.latencyFrames()==latency);
    CHECK(expected==capture(s,rate,13));
    Audio out(2*(latency+p.frames));
    Transport live(rate);
    live.publish(s);live.setLoop(false);live.play();
    watching=true;
    for(int i=0;i<latency+p.frames;i+=127)
        live.render(out.data()+i*2,std::min(127,latency+p.frames-i));
    watching=false;
    CHECK(!allocations && !frees);
    CHECK(std::all_of(out.begin(),out.begin()+2*latency,[](float x){return x==0;}));
    CHECK(std::equal(expected.begin(),expected.end(),out.begin()+2*latency));
    compareFile(s,expected,rate);
    std::cout<<rate<<" Hz: live pulls, 3 parallel paths and 4 compensated delays; "<<latency<<" frames startup\n";
}
}
int main() {
    for(int hz:{44100,48000}) {floorAndCeiling(hz);multiroute(hz);}
}
