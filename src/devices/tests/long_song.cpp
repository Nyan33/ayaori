// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "check.hpp"
#include "../transport.hpp"
#include <cmath>
#include <chrono>
#include <fstream>
#include <limits>
#include <iostream>

using namespace ayaori;
namespace {
constexpr int bar=4*PPQ;
void rejectChange(std::string wire,std::string before,std::string after) {
    auto offset=wire.find(before);
    CHECK(offset!=wire.npos);
    wire.replace(offset,before.size(),after);
    reject([&]{(void)decode(wire);});
}
void migration() {
    int version=0;
    auto old=readSong("playlist-v10.ayaori",&version);
    CHECK(version==10 && old.endTick()==SongTicks && old.minimumTicks==SongTicks);
    const auto legacy=encode(old);
    CHECK(decode(legacy,&version)==old && version==10);
    rejectChange(legacy,"[7680,15360]","[0,0]");
    rejectChange(legacy,"[7680,15360]","[0,38400]");
    rejectChange(legacy,"[1,0,960,17280]","[1,0,960,38400]");
    old.cycle={};
    CHECK(decode(encode(old),&version)==old && version==10);
    CHECK((old.loopRange()==Cycle{0,SongTicks}));
    auto next=old;
    next.cycle={0,SongTicks};
    CHECK(decode(encode(next),&version)==next && version==11);
    next.minimumTicks=0;
    next.tracks[0].placements[1].first=128*bar;
    CHECK(next.endTick()==132*bar && next.loopRange()==next.cycle);
    CHECK(next.meter.set({80*bar,7,8}));
    const auto wide=encode(next);
    const auto reopened=decode(wide,&version);
    CHECK(reopened==next && encode(reopened)==wide && version==11);
    CHECK(reopened.tracks[0].clips==old.tracks[0].clips && reopened.nextId==old.nextId);
    CHECK(reopened.rack==old.rack && reopened.automation==old.automation);
    rejectChange(wide,"\"schema\":11","\"schema\":10");
    rejectChange(wide,"\"minimumTicks\":0","\"minimumTicks\":1");
    rejectChange(wide,"[1,1,15360,15360,491521]","[1,1,15360,15360,2147483647]");
    std::cout << "v10 fixed duration and phase preserved; v11 explicit range and placement roundtrip\n";
}
void guards() {
    namespace fs=std::filesystem;
    const auto unique=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const auto path=fs::temp_directory_path()/("ayaori-schema-"+unique+".ayaori");
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove(path,ec);}
    } cleanup{path};
    // Open a real old manifest, then exercise the normal atomic overwrite
    // path. A future version must not be clobbered even by Save As.
    CHECK(fs::copy_file("playlist-v10.ayaori",path));
    int schema=0;
    auto s=readSong(path,&schema);
    CHECK(schema==10);
    s.minimumTicks=0;
    saveSong(s,path);
    CHECK(readSong(path,&schema)==s && schema==11);
    auto future=encode(s);
    rejectChange(future,"\"ppq\":960","\"ppq\":480");
    rejectChange(future,"\"ppq\":960","\"ppq\":2147483647");
    future.replace(future.find("\"schema\":11"),11,"\"schema\":13");
    CHECK(future.starts_with("{\"schema\":13,\"ppq\":960,"));
    {
        std::ofstream out(path,std::ios::binary);
        CHECK(out<<future);
    }
    reject([&]{(void)readSong(path);});
    reject([&]{saveSong(s,path);});
    reject([&]{saveSong(readSong("v1.ayaori"),path);});
    {
        std::ifstream in(path,std::ios::binary);
        std::string bytes{std::istreambuf_iterator<char>(in),{}};
        CHECK(bytes==future);
    }
    auto stage=path;stage+=".saving";
    CHECK(!fs::exists(stage));
    std::cout << "Atomic v10 -> v11 overwrite; v13 read and replacement refused byte-for-byte; invalid PPQ refused\n";
}
void frameHeadroom() {
    static_assert(PPQ==960);
    constexpr int hz=192000;
    constexpr int64_t maxFrames=int64_t(MaxSongTicks)*hz/PPQ;
    static_assert(maxFrames+int64_t(120)*hz<std::numeric_limits<int>::max());
    auto song=Song::blank(60);
    song.minimumTicks=0;
    CHECK(song.activate(1));
    auto& t=song.tracks[1];
    t.placements[0]={Step,Step,MaxSongTicks-Step};
    t.clips[0].notes.push_back({song.nextId++,0,Step,50,100});
    t.clips[0].notes.front().slides.push_back({0,Step,62});
    song.cycle={MaxSongTicks-Step,MaxSongTicks};
    CHECK(song.create(Tempo) && song.endTick()==MaxSongTicks);
    CHECK(song.meter.set({MaxSongTicks-Step,1,16}));
    const auto p=compile(song,hz);
    CHECK(p.frames==maxFrames && p.tones.size()==1 && p.tones[0].end==maxFrames);
    CHECK(p.clock.tick(p.frames-1)==MaxSongTicks-1);
    auto final=p.clock.frame(MaxSongTicks-1);
    CHECK(p.frames-final==200);
    std::array<float,1024> block{};
    devices::Transport host(hz);
    host.publish(song);
    host.jump(MaxSongTicks-1);host.play();host.render(block.data(),512);
    CHECK(host.tick()==p.clock.tick(p.cycleFirst+312));
    CHECK(std::any_of(block.begin(),block.end(),[](float v){return std::abs(v)>.001f;}));
    reject([&]{(void)timeline(song,hz,MaxSongTicks+1);});
    reject([&]{(void)compile(song,hz,MaxSongTicks+1);});
    song.minimumTicks=MaxSongTicks+Step;
    CHECK(!song.valid());
    std::cout << "60 BPM / 192 kHz: " << maxFrames << " frames, "
              << std::numeric_limits<int>::max()-maxFrames << " spare signed addresses, final tick wraps\n";
}
void emptyAuto() {
    auto s=Song::blank();
    s.minimumTicks=0;
    auto path=std::filesystem::current_path()/"long-song-auto.ayaori";
    for(int stage=0;stage<4;++stage) {
        if(stage==1)CHECK(s.activate(MaxTracks-1));
        auto& row=s.tracks.back();
        if(stage==2) {
            row.external.binding=std::make_shared<VstBinding>(
                VstBinding{std::string(32,'a'),std::string(64,'b'),{4,5,6}});
        }
        if(stage==3) {
            row.placements[0]={bar,bar,128*bar};
            row.clips[0].notes.push_back({s.nextId++,0,PPQ,45,95});
        }
        CHECK(s.valid() && s.endTick()==(stage<3?SongTicks:129*bar));
        saveSong(s,path);
        int schema=0;
        const auto reopened=readSong(path,&schema);
        CHECK(schema==11 && reopened==s && reopened.minimumTicks==0);
        const auto p=compile(reopened);
        CHECK(p.endTick==s.endTick() && p.usesVst.back()==(stage>=2));
    }
    std::filesystem::remove(path);
    std::cout << "Auto length: blank, empty track and opaque VST3 with/without late notes reopen intact\n";
}
void placement() {
    auto song=Song::blank();
    CHECK(song.endTick()==SongTicks && !song.contentTicks());
    CHECK(song.activate(1));
    auto& t=song.tracks[1];
    t.clips[0].notes.push_back({song.nextId++,0,PPQ,48,100});
    t.clips[1].notes.push_back({song.nextId++,0,PPQ,60,100});
    t.placements[0]={PPQ,2*bar,511*bar};
    t.placements[1]={PPQ,bar,128*bar};
    CHECK(song.valid() && song.contentTicks()==513*bar);
    int attacks=0;
    forEachPlacedNote(song,1,[&](const Note& n,int tick,int length){
        CHECK(length==PPQ && (attacks>=4 ? n.pitch==48 : n.pitch==60));
        CHECK(tick==(attacks>=4?511*bar+(attacks-4)*PPQ:128*bar+attacks*PPQ));
        ++attacks;
    });
    CHECK(attacks==12);
    attacks=0;
    forEachPlacedNote(song,1,[&](const Note&,int tick,int length){
        CHECK(length==PPQ && tick==512*bar+attacks*PPQ);
        ++attacks;
    },512*bar+Step,512*bar+PPQ+Step);
    CHECK(attacks==2);
    t.placements[1].first=512*bar;
    CHECK(!song.valid());
    t.placements[1].first=MaxSongTicks-bar;
    CHECK(song.valid() && song.endTick()==MaxSongTicks);
    t.placements[1].first+=Step;
    CHECK(!song.valid());
    std::cout << "Bar 129 before bar 512; viewport keeps sustained notes and untrimmed lengths\n";
}
void longClock() {
    auto s=Song::blank(132);
    CHECK(s.activate(1));
    s.minimumTicks=0;
    CHECK(s.place(Tempo,0,129*bar,-1));
    s.automation.back().keys={{0,74,false},{128*bar,179,true},{129*bar,82,true}};
    CHECK(s.place(Tempo,129*bar,512*bar,-1));
    s.automation.back().keys={{129*bar,158,false},{512*bar,60,false}};
    CHECK(s.place({Param::Gain,2},511*bar,512*bar,1));
    auto& a=s.automation.back();
    a.keys={{511*bar,10,false},{511*bar+Step,25,true},{512*bar,100,true}};
    CHECK(a.reposition(1900*bar,1902*bar,1));
    CHECK(a.keys[1].tick==1900*bar+2*Step);
    CHECK(s.endTick()==1902*bar && s.valid());
    CHECK(s.meter.set({128*bar+Step,7,8}) && s.meter.set({511*bar,5,16}));
    CHECK(decode(encode(s))==s);
    for(int tick=0;tick<=MaxSongTicks;tick+=Step)
        CHECK(s.meter.tick(s.meter.position(tick))==tick);
    const auto frozen=s;
    CHECK(!a.reposition(MaxSongTicks-Step,MaxSongTicks+Step,1) && s==frozen);
    for(int rate:{8000,44100,48000,96000,192000}){
        const auto p=compile(s,rate,MaxSongTicks);
        CHECK(p.endTick==MaxSongTicks && p.clock.endTick==MaxSongTicks);
        CHECK(p.frames==p.clock.frame(MaxSongTicks));
        auto check=[&](int tick){
            const int sample=p.clock.frame(tick);
            CHECK(p.clock.tick(sample)==tick);
            if(tick>0)CHECK(p.clock.tick(sample-1)==tick-1);
        };
        for(int tick=0;tick<MaxSongTicks;tick+=109)check(tick);
        for(int boundary:{128*bar,129*bar,512*bar,1900*bar,1902*bar,MaxSongTicks})
            for(int t=boundary-2;t<=std::min(boundary+2,MaxSongTicks);++t)check(t);
        const double a=128*4*60.*std::log(179./74.)/(179.-74.);
        const double b=4*60./179.;
        const double c=(512-129)*4*60.*std::log(60./158.)/(60.-158.);
        CHECK(p.clock.frame(512*bar)==std::lround((a+b+c)*rate));
        CHECK(p.frames==std::lround((a+b+c+8192-512*4)*rate));
    }
    CHECK(s==frozen);
    std::cout << "Meter, tempo ramps, adjacent jumps, distant automation and exact clock inversion at 8..192 kHz\n";
}
void outsideCycle() {
    auto s=Song::blank(120);
    CHECK(s.activate(1));
    s.tracks[1].clips[0].notes.push_back({s.nextId++,0,PPQ,48,100});
    s.cycle={1900*bar,1900*bar+Step};
    CHECK(s.create(Tempo));
    s.automation.back().keys.back().value=164;
    CHECK(s.valid() && s.endTick()==SongTicks && s.loopRange()==s.cycle);
    for(int rate:{44100,48000}) {
        const auto p=compile(s,rate);
        const int first=p.clock.frame(s.cycle.first),end=p.clock.frame(s.cycle.end);
        CHECK(p.range(false).end==p.frames && p.endTick==SongTicks && p.clock.endTick==s.cycle.end);
        CHECK(p.range(true).first==first && p.range(true).end==end && first>p.frames);
        CHECK(std::abs(end-first-rate*60.*Step/(164*PPQ))<1.);
        devices::Transport out(rate);
        out.publish(s);
        out.play();
        std::array<float,1024> block{};
        int offset=0;
        for(int i=0;i<32;++i) {
            if(i%3==1)out.publish(s);
            const int n=127+i*11;
            block.fill(1);
            out.render(block.data(),n);
            CHECK(std::all_of(block.begin(),block.begin()+2*n,[](float x){return x==0;}));
            offset=(offset+n)%(end-first);
            CHECK(out.tick()==p.clock.tick(first+offset));
        }
        out.setLoop(false);
        out.jump(0);
        out.render(block.data(),512);
        CHECK(std::any_of(block.begin(),block.end(),[](float x){return x!=0;}));
        const int free=1910*bar;
        out.publish(s,free+bar);
        out.jump(free);
        out.render(block.data(),512);
        CHECK(out.playing() && out.tick()>=free && s.endTick()==SongTicks);
        out.jump(free+bar-1);
        out.render(block.data(),512);
        CHECK(!out.playing() && out.tick()==free+bar);
    }
    std::cout << "Distant silent loop survives live edits and does not change whole-song or transient seek bounds\n";
}
}
int main() {
    migration();
    guards();
    frameHeadroom();
    emptyAuto();
    placement();
    longClock();
    outsideCycle();
}
