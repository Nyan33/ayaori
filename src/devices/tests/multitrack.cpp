// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../factory_bank.hpp"
#include "../transport.hpp"
#include "check.hpp"
#include "watch_heap.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
constexpr int last = MaxTracks-1;
bool audible(const auto& audio) {
    return std::any_of(audio.begin(),audio.end(),[](float f){ return std::abs(f)>.00001f; });
}
void migration() {
    // v5/v8/v9 fixtures were written by 40bc489. V9 uses opaque, synthetic
    // IDs and state; reading a project is never permission to load a binary.
    constexpr const char* names[] = {"v1.ayaori","v2.ayaori","studio-v3.ayaori",
        "v4.ayaori","studio-v5.ayaori","rack-v6.ayaori","kinu-v7.ayaori",
        "kinu-v8.ayaori","studio-v9.ayaori"};
    int expected=0;
    for (auto path:names) {
        int schema=0;
        const auto before=readSong(path,&schema);
        CHECK(schema==++expected && before.valid());
        CHECK(before.trackCount()==LegacyTracks && before.freeTrack()==LegacyTracks);
        CHECK(before.rack.bus[LegacyTracks]==FxBus{});
        if (schema==4 || schema==6) CHECK(before.rack.bus[Master].count==3);
        if (schema==5 || schema>=8) CHECK(before.rack.bus[Master].count==1);
        CHECK(decode(encode(before),&schema)==before);
        CHECK(schema==(expected==1?2:expected==4?6:expected));
        auto expanded=before;
        CHECK(expanded.activate(last));
        CHECK(expanded.tracks[last].clips[0].id==before.nextId);
        CHECK(expanded.nextId==before.nextId+2);
        const auto wire=encode(expanded);
        const auto after=decode(wire,&schema);
        CHECK(schema==10 && after==expanded && encode(after)==wire);
        CHECK(after.automation==before.automation && after.rack==before.rack);
        for (int t=0;t<LegacyTracks;++t) CHECK(after.tracks[t]==before.tracks[t]);
        Stream a(before),b(after);
        std::vector<float> x(8192),y(x.size());
        a.render(0,4096,x.data());
        b.render(0,4096,y.data());
        CHECK(x==y);
    }
    std::cout << "Schemas 1..9 retained original IDs, sound and Master when promoted to 10\n";
}
void lifecycle() {
    History h;
    auto& song=h.song;
    song=Song::blank(149);
    CHECK(song.valid() && !song.trackCount() && song.freeTrack()==0);
    CHECK(decode(encode(song))==song);
    CHECK(!song.activate(-1) && !song.activate(Master));
    CHECK(!song.create({Param::Gain,MaxTracks}));
    for (int t=0;t<MaxTracks;++t) {
        const auto before=song;
        CHECK(song.freeTrack()==t && song.activate(t));
        const int next=song.nextId;
        CHECK(song.activate(t) && song.nextId==next);
        auto& tr=song.tracks[t];
        tr.name="音 · Бас "+std::to_string(t+1);
        tr.generator=(t+1)%3;
        CHECK(supportsSlides(song,t)==(tr.generator!=0));
        tr.clips[0].notes.push_back({song.nextId++,0,PPQ,48+t,105});
        song.duplicate(t,0);
        CHECK(h.commit(before));
    }
    CHECK(song.trackCount()==MaxTracks && song.freeTrack()==-1);
    const auto full=song;
    CHECK(h.undo() && song.freeTrack()==last && song.valid());
    CHECK(h.redo() && song==full);
    for (int t=0;t<MaxTracks;++t) CHECK(h.undo());
    CHECK(song==Song::blank(149));
    for (int t=0;t<MaxTracks;++t) CHECK(h.redo());
    CHECK(song==full && song.valid());
    int schema=0;
    CHECK(decode(encode(song),&schema)==song && schema==10);
    auto exhausted=Song::blank();
    exhausted.nextId=999999999;
    CHECK(!exhausted.activate(last) && exhausted.valid() && !exhausted.tracks[last].active);
    std::cout << MaxTracks << " independent instruments, duplicate, undo/redo and UTF-8 labels passed\n";
}
void removeAndReuse() {
    for (int t:{0,3,last}) {
        History h;
        auto& s=h.song;
        CHECK(s.activate(t));
        auto& tr=s.tracks[t];
        tr.name="To remove";
        tr.clips[0].notes.push_back({s.nextId++,0,PPQ,48,100});
        s.rack.bus[t].append(Fx::Delay);
        s.rack.instruments[t].kinu=KinuPresets.back().patch;
        CHECK(s.place({Param::Macro1,t+1},0,PPQ,1));
        CHECK(s.place({Param::Gain,2},0,PPQ,t));
        CHECK(s.place(Tempo,0,PPQ,t));
        CHECK(s.valid());
        const auto before=s;
        CHECK(!s.removeTrack(-1) && !s.removeTrack(Master));
        CHECK(s.removeTrack(t) && !s.removeTrack(t));
        CHECK(h.commit(before) && s.valid() && !tr.active && s.freeTrack()==std::min(t,LegacyTracks));
        CHECK(s.automation.size()==3 && s.automation[0].lane==-1 && s.automation[1].lane==-1 && s.automation[2].lane==-1);
        CHECK(s.find({Param::Gain,2}) && s.find(Tempo));
        auto absent=s.automation[0];
        CHECK(absent.target.key.orphan==absent.id && absent.info.name=="Kinu · Macro 1" &&
              absent.info.source=="To remove" && absent.keys.size()==before.automation[0].keys.size());
        for(size_t i=0;i<absent.keys.size();++i){
            const auto& a=absent.keys[i];const auto& b=before.automation[0].keys[i];
            CHECK(a.tick==b.tick && a.hold==b.hold && std::lround(absent.info.native(a.value))==b.value);
        }
        CHECK(!s.find({Param::Macro1,t+1}));
        CHECK(s.retainedPatterns.size()==1 && s.retainedPatterns[0].clip==before.tracks[t].clips[0]);
        CHECK(s.nextId==before.nextId+(t<LegacyTracks?1:0));
        CHECK(tr.clips[1].id==(t<LegacyTracks ? before.tracks[t].clips[1].id : 0));
        CHECK(decode(encode(s))==s);
        const auto removed=s;
        CHECK(h.undo() && s==before && h.redo() && s==removed);
        CHECK(s.activate(t) && s.valid() && s.rack.bus[t]==FxBus{} && tr.name.empty());
        CHECK(!s.attached(absent) && !s.find({Param::Macro1,t+1}) && *s.clipById(absent.id)==absent);
        const int expected=before.nextId;
        CHECK(tr.clips[0].id!=s.retainedPatterns[0].clip.id);
        CHECK(tr.clips[0].id==expected && tr.clips[0].notes.empty());
    }
    std::cout << "Track removal detaches owned curves; foreign lanes and undo survive\n";
}
void rejectHidden() {
    const auto original=Song::blank();
    const auto invalid=[&](auto change) {
        auto bad=original;change(bad);
        CHECK(!bad.valid());
        reject([&]{(void)encode(bad);});
    };
    invalid([](auto& s){s.rack.bus[last].append(Fx::Eq);});
    invalid([](auto& s){s.rack.instruments[3].kinu=KinuPresets.back().patch;});
    invalid([](auto& s){s.tracks[0].gain=94;});
    invalid([](auto& s){s.tracks[0].emptyAudio=true;});
    invalid([](auto& s){s.tracks[2].clips[0].notes.push_back({s.nextId++,0,Step,60,127});});
    invalid([](auto& s){s.tracks[3].clips[0].id=s.nextId++;});
    invalid([](auto& s){s.tracks[last].active=true;});
    invalid([](auto& s){s.activate(last);s.tracks[last].name="\xed\xa0\x80";});
    const auto corrupt=[&](std::string key,std::string replacement) {
        auto text=encode(original);
        auto pos=text.find(key);
        CHECK(pos!=text.npos);
        text.replace(pos,key.size(),replacement);
        reject([&]{(void)decode(text);});
    };
    corrupt("\"schema\":10","\"schema\":9");
    corrupt("\"id\":16,","\"id\":17,");
    corrupt("\"gain\":76","\"gain\":75");
    corrupt("[0,\"\",0]","[0,\"6100\",0]");
    corrupt("[0,\"\",0]","[0,\"\",2]");
    corrupt("[1,0],[1,0]","[1,0]");
    std::cout << "Inactive payloads, damaged ID/count, invalid UTF-8 and mislabeled schema refused\n";
}
void transport() {
    auto s=Song::blank();
    CHECK(s.activate(last) && s.create(Tempo));
    s.automation.back().keys.back().value=187;
    s.tracks[last].generator=1;
    s.tracks[last].clips[0].notes.push_back({s.nextId++,PPQ,PPQ,53,112});
    s.cycle={PPQ,PPQ+Step};
    for (int rate:{44100,48000}) {
        const auto plan=compile(s,rate);
        const int first=plan.cycleFirst, span=plan.cycleEnd-first, count=3*span+137;
        std::vector<float> reference(2*span),main(2*count),track(main.size()),plain(main.size());
        render(plan,first,span,reference.data());
        CHECK(audible(reference));
        std::array<float*,MaxTracks> taps{};
        taps[last]=track.data();
        renderBuses(plan,0,count,plain.data(),taps,true);
        CHECK(plain==track);
        Transport out(rate);
        out.publish(s);
        out.play();
        watching=true;
        out.render(main.data(),count);
        watching=false;
        CHECK(!allocations && !frees && out.tick()==plan.clock.tick(first+137));
        CHECK(out.meters().bus[last].left>0 && main==plain);
        for (int i=0;i<2*count;++i) CHECK(main[i]==reference[i%(2*span)]);
        out.setLoop(false);
        out.jump(s.cycle.end);
        out.render(main.data(),257);
        render(plan,plan.cycleEnd,257,plain.data());
        CHECK(std::equal(main.begin(),main.begin()+514,plain.begin()));
    }
    std::cout << "Track 16: sparse transport, master and tap match across repeated tempo-ramped boundaries\n";
}
void routes() {
    auto s=Song::blank();
    for (int t=0;t<MaxTracks;++t) {
        CHECK(s.activate(t));
        auto& tr=s.tracks[t];
        tr.generator=(t+1)%3;
        tr.clips[0].notes.push_back({s.nextId++,0,2*PPQ,48+t,108});
        tr.gain=13;
        CHECK(s.create({Param::Gain,t+1}));
        CHECK(s.create({Param::Mute,t+1}));
    }
    const auto bank=SoundFont::parse(factoryBank());
    s.rack.instruments[last]={true,bank,0,0};
    auto& synth=s.rack.instruments[last-1];
    synth.enabled=true;
    synth.kinu=KinuPresets.back().patch;
    CHECK(s.create({Param::Macro1,last}));
    s.automation.back().keys.back().value=70;
    auto sample=std::make_shared<Sample>(Sample{Rate,1,{25000,11000,7200,5200,1900,500,0}});
    s.tracks[11].sample={sample,60};
    s.tracks[11].placements[0]={PPQ,2*PPQ};
    s.tracks[11].balance=83;
    s.tracks[last].clips[0].notes.front().slides.push_back({Step,Step,67,-20,15,115});
    s.rack.bus[last].append(Fx::Eq);
    s.rack.bus[3].add(Utility{true,false,-30});
    s.rack.bus[Master].add(Utility{true,false,-40});
    s.master=72;
    CHECK(s.valid());
    const auto restored=decode(encode(s));
    CHECK(s==restored && restored.rack.instruments[last].font);
    for (int rate:{44100,48000,96000}) {
        Stream stream(restored,rate);
        constexpr int count=4097;
        std::vector<float> master(2*count),partial(master.size()),sum(master.size());
        std::vector<std::vector<float>> outputs(MaxTracks,std::vector<float>(2*count));
        std::array<float*,MaxTracks> taps{};
        for (int t=0;t<MaxTracks;++t) taps[t]=outputs[t].data();
        watching=true;
        stream.player.render(stream.plan,0,count,master.data(),false,taps);
        watching=false;
        CHECK(allocations==0 && frees==0);
        for (int t=0;t<MaxTracks;++t) {
            CHECK(audible(outputs[t]));
            CHECK(stream.player.meters().bus[t].left>0);
            for (std::size_t i=0;i<sum.size();++i) sum[i]+=outputs[t][i];
        }
        CHECK(audible(master) && master!=sum && stream.player.meters().bus[Master].left>0);
        for (int i=0;i<count;) {
            const int n=std::min(count-i,1+i%137);
            stream.render(i,n,partial.data()+2*i);
            i+=n;
        }
        CHECK(master==partial);
        CHECK(audible(Cue(restored,last,69,105,rate).audio));
    }
    std::cout << "All taps active; SF2, Kinu, sample, automation, independent mixer and master, 44.1/48/96 kHz\n";
}
}
int main() try {
    static_assert(sizeof(Song)<16384 && sizeof(Stream)<65536 && sizeof(Transport)<65536);
    migration();
    lifecycle();
    removeAndReuse();
    rejectHidden();
    transport();
    routes();
} catch (const std::exception& e) {std::cerr << e.what() << '\n';return 1;}
