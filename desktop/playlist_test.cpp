// SPDX-License-Identifier: GPL-3.0-only
#include "sound.hpp"
#include "project.hpp"
#include "src/devices/tests/check.hpp"
#include "src/devices/tests/watch_heap.hpp"
#include <QCoreApplication>
#include <iostream>

using namespace ayaori;

static void interchange() {
    int schema=0;
    for(const auto& path:{"v1.ayaori","v2.ayaori","studio-v3.ayaori","kinu-v7.ayaori"}){
        auto old=readSong(path,&schema);
        CHECK(old.tracks[0].active && old.tracks[1].active && old.tracks[2].active);
        CHECK(old.cycle==Cycle{} && !old.scaleRoot && !old.scaleMode && !old.scaleSnap);
        CHECK(decode(encode(old))==old);
        old.cycle={PPQ,3*PPQ};
        const auto legacy=encode(old);
        CHECK(decode(legacy,&schema)==old && schema==10 && old.loopEnabled());
        old.setLoopEnabled(false);
        const auto off=encode(old);const auto loaded=decode(off,&schema);
        CHECK(schema==19 && !loaded.loopEnabled() && loaded.cycle==old.cycle && loaded==old);
        old.setLoopEnabled(true);CHECK(encode(old)==legacy);
        auto bad=off;auto mark=bad.find("\"loopEnabled\":0");
        CHECK(mark!=std::string::npos);
        bad.replace(mark,15,"\"loopEnabled\":2");reject([&]{decode(bad);});
        old.cycle={};old.setLoopEnabled(true);
        CHECK(decode(encode(old),&schema)==old && schema==19 && old.loopEnabled());
    }
    auto modern=readSong("kinu-v7.ayaori");
    for(auto& inst:modern.rack.instruments)if(inst.kinu)inst.kinu->macro[0]=77;
    CHECK(decode(encode(modern),&schema)==modern && schema==8);
    modern.scaleMode=2;modern.scaleRoot=11;modern.scaleSnap=true;
    CHECK(decode(encode(modern),&schema)==modern && schema==10);
    auto s=Song::blank(138);
    CHECK(s.valid() && s.freeTrack()==0 && compile(s).events.empty());
    CHECK(decode(encode(s),&schema)==s && schema==10);
    CHECK(!s.activate(-1) && !s.activate(int(s.tracks.size())));
    CHECK(s.activate(0) && s.activate(1) && s.freeTrack()==2);
    s.tracks[0].name="Low \"A\"";
    s.tracks[1].name="音色";
    s.tracks[1].generator=2;
    s.tracks[1].clips[0].notes.push_back({s.nextId++,0,PPQ,60,101});
    auto file=encode(s);
    CHECK(decode(file)==s);
    auto corrupt=[&](std::string from,std::string to){
        auto bad=file;auto pos=bad.find(from);CHECK(pos!=std::string::npos);
        bad.replace(pos,from.size(),to);reject([&]{decode(bad);});
    };
    corrupt("\"cycle\":[0,30720]","\"cycle\":[2160,960]");
    corrupt("\"cycle\":[0,30720]","\"cycle\":[0,30719]");
    corrupt("\"scale\":[0,0,0]","\"scale\":[0,0,2]");
    corrupt("\"channels\":[[1,\"","\"channels\":[[2,\"");
    corrupt("\"channels\":[[1,\"","\"channels\":[[1,\"0");
    s.tracks[1].active=false;CHECK(!s.valid());
}

static void placements() {
    auto s=Song::blank();CHECK(s.activate(0) && s.activate(1));
    const Target gain{Param::Gain,1};
    CHECK(!s.place(gain,Step,PPQ,2));
    int first=s.place(gain,PPQ,3*PPQ,1);
    CHECK(first && s.clipById(first) && s.valid());
    CHECK(!s.place(gain,2*PPQ,4*PPQ,1));
    s.automation.back().keys={{PPQ,20,false},{2*PPQ,95,false},{3*PPQ,55,true}};
    CHECK(s.place(gain,3*PPQ,5*PPQ,0));
    s.automation.back().keys={{3*PPQ,0,true},{5*PPQ,80,true}};
    CHECK(s.value(gain,0)==76 && s.value(gain,PPQ)==20 && s.value(gain,2*PPQ)==95);
    CHECK(s.value(gain,3*PPQ)==0 && s.value(gain,6*PPQ)==80);
    CHECK(s.place(Tempo,PPQ,2*PPQ,1));
    s.automation.back().keys={{PPQ,60,true},{2*PPQ,180,true}};
    CHECK(s.place(Tempo,2*PPQ,3*PPQ,0));
    s.automation.back().keys={{2*PPQ,120,false},{3*PPQ,180,false}};
    CHECK(s.value(Tempo,0)==120 && s.value(Tempo,PPQ)==60 && s.value(Tempo,2*PPQ)==120);
    CHECK(s.value(Tempo,4*PPQ)==180 && decode(encode(s))==s);
    auto shifted=s.automation[0];
    CHECK(shifted.reposition(2*PPQ,4*PPQ,1) && !s.accepts(shifted));
    CHECK(shifted.reposition(5*PPQ,9*PPQ,0) && s.accepts(shifted));
    CHECK(shifted.keys[1].tick==7*PPQ && shifted.keys[1].value==95 && shifted.target==gain);
    for(int rate:{44100,48000}){
        auto plan=compile(s,rate);
        CHECK(plan.clock.frame(PPQ)==rate/2 && plan.clock.frame(2*PPQ)==3*rate/2);
        CHECK(plan.clock.frame(3*PPQ)==int(std::lround((1.5+std::log(1.5))*rate)));
        CHECK(std::abs(plan.gains[0][PPQ].gain-.2)<1e-6);
        CHECK(plan.gains[0][3*PPQ].gain==0 && plan.gains[0][3*PPQ-1].gain>.54);
    }
    auto invalid=encode(s);
    auto index=invalid.find("\"clips\":[[",invalid.find("\"playlist\""));
    CHECK(index!=std::string::npos);
    invalid.insert(index+10,"9");reject([&]{decode(invalid);});
}

static void loopPlayback(int focus) {
    auto s=demo();
    s.cycle={PPQ,PPQ+Step};
    CHECK(s.place(Tempo,0,8*PPQ,-1));
    s.automation.back().keys={{0,103,false},{8*PPQ,169,false}};
    auto p=compile(s);
    auto sound=std::make_unique<ui::Sound>(true);
    sound->monitor.focus=focus;
    sound->publish(compile(s));sound->loop(true);CHECK(sound->start());
    const int first=p.cycleFirst,limit=p.cycleEnd;
    CHECK(first>0 && limit>first);
    std::vector<float> one(2*(limit-first));
    devices::Player ref(p);
    ref.render(p,first,limit-first,one.data());
    CHECK(std::any_of(one.begin(),one.end(),[](float f){return std::abs(f)>.0001f;}));
    int cursor=0;
    for(int n:{49,127,255,512,919,21173,592,1092}){
        std::vector<float> actual(n*2);
        watching=true;sound->pull(actual.data(),n);watching=false;
        CHECK(!allocations && !frees);
        for(int i=0;i<n;++i){
            CHECK(actual[i*2]==one[cursor*2] && actual[i*2+1]==one[cursor*2+1]);
            if(++cursor==limit-first)cursor=0;
        }
        CHECK(sound->position()==first+cursor);
    }
    sound->loop(false);sound->seek(limit-13);
    std::array<float,512> expected{},actual{};
    sound->pull(actual.data(),256);ref.render(p,limit-13,256,expected.data());
    CHECK(actual==expected && sound->position()==limit+243);
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    interchange();placements();
    loopPlayback(-1);loopPlayback(devices::Master);
    std::cout << "Playlist schema, gain, tempo, cyclic sample boundaries and allocation checks passed\n";
}
