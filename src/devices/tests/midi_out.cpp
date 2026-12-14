// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../../../midi.hpp"
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <sstream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
void tamper(std::string wire,std::string_view before,std::string_view after) {
    auto offset=wire.find(before);
    CHECK(offset!=wire.npos);
    wire.replace(offset,before.size(),after);
    reject([&]{(void)decode(wire);});
}
void roundtrip() {
    int schema=0;
    auto old=readSong("playlist-v11.ayaori",&schema);
    CHECK(schema==11 && !old.rack.hasMidiRouting());
    const auto legacy=encode(old);
    CHECK(decode(legacy,&schema)==old && schema==11);
    auto s=old;
    CHECK(s.activate(15));
    auto& inst=s.rack.instruments[15];
    inst=Instrument::midiOut(256);
    s.tracks[15].name="MIDI Out";
    s.tracks[15].placements[1]={PPQ,8*PPQ,128*4*PPQ};
    s.tracks[15].clips[1].notes.push_back({s.nextId++,0,Step,63,94});
    CHECK(s.valid() && !supportsSlides(s,15) && s.rack.hasMidiRouting());
    auto& bus=s.rack.bus[0];
    const int first=bus.append(Fx::Neptunia);
    CHECK(first && bus.get<Neptunia>(first)==Neptunia{true});
    bus.get<Neptunia>(first)={true,-1200,1199,73,0,500,false,256};
    const int second=bus.duplicate(first);
    CHECK(second!=first && second!=0);
    bus.find(second)->mix=27;
    bus.get<Neptunia>(second)={false,1200,-1200,0,500,0,true,1};
    CHECK(bus.move(second,0));
    s.rack.bus[Master].add(Neptunia{true});
    const auto wire=encode(s);
    CHECK(wire.starts_with("{\"schema\":12") && wire.find("\"rackSchema\":12")!=wire.npos);
    auto recovered=decode(wire,&schema);
    CHECK(schema==12 && recovered==s && encode(recovered)==wire);
    CHECK(!recovered.rack.hasVoiceKey());
    // Each of the 48 keys survives serialisation on a bypassed insert with
    // Auto disabled. A different recipient remains independent, including
    // its original port. C + Chromatic must use the exact legacy wire bytes.
    auto& pitch=bus.get<Neptunia>(first);
    for(int key=0;key<12;++key)for(int mode=0;mode<4;++mode){
        pitch.tonic=key; pitch.scale=mode;
        for(bool automatic:{false,true}){
            pitch.chromatic=automatic;
            pitch.enabled=automatic;
            const auto encoded=encode(s);
            CHECK(decode(encoded,&schema)==s && schema==(key||mode?13:12));
            CHECK(encode(decode(encoded))==encoded);
            if(!automatic){
                auto& note=s.tracks[15].clips[1].notes.front();
                note.pitch=key%2?LowestKey:HighestKey;
                const auto wide=encode(s);
                CHECK(decode(wide,&schema)==s && schema==14);
                CHECK(wide.find(key||mode?"\"rackSchema\":13":"\"rackSchema\":12")!=wide.npos);
                tamper(wide,"\"schema\":14",key||mode?"\"schema\":13":"\"schema\":12");
                note.pitch=63;
            }
        }
    }
    pitch.enabled=true;pitch.chromatic=false;
    const auto keyed=encode(s);
    tamper(keyed,"\"schema\":13","\"schema\":12");
    tamper(keyed,"\"rackSchema\":13","\"rackSchema\":12");
    tamper(keyed,"\"schema\":13","\"schema\":14");
    for(auto invalid:{",-1,3]",",12,3]",",11,-1]",",11,4]",",0,0]","]"})
        tamper(keyed,"256,11,3]",std::string("256")+invalid);
    pitch.tonic=0;pitch.scale=0;
    CHECK(encode(s)==wire);
    auto& master=s.rack.bus[Master].get<Neptunia>(s.rack.bus[Master].first(Fx::Neptunia));
    master.tonic=1;
    CHECK(decode(encode(s),&schema)==s && schema==13);
    master.tonic=0;
    CHECK(encode(s)==wire);
    tamper(wire,"\"schema\":12","\"schema\":11");
    tamper(wire,"\"rackSchema\":12","\"rackSchema\":8");
    tamper(wire,"\"neptunia\"","\"untested\"");
    tamper(wire,"[1,\"\",0,0,-60,256]","[1,\"\",0,0,-60,257]");
    tamper(wire,"[1,\"\",0,0,-60,256]","[1,\"\",0,0,-60,0]");
    tamper(wire,"[1,\"\",0,0,-60,256]","[1,\"\",0,0,-60,-1]");
    for(auto invalid:{"[1,-1201,1199,73,0,500,0,256]","[1,-1200,1201,73,0,500,0,256]",
                      "[1,-1200,1199,101,0,500,0,256]","[1,-1200,1199,73,-1,500,0,256]",
                      "[1,-1200,1199,73,0,501,0,256]","[1,-1200,1199,73,0,500,2,256]",
                      "[1,-1200,1199,73,0,500,0,0]","[1,-1200,1199,73,0,500,0,257]"})
        tamper(wire,"[1,-1200,1199,73,0,500,0,256]",invalid);
    namespace fs=std::filesystem;
    const auto stamp=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto path=fs::temp_directory_path()/("ayaori-routed-"+stamp+".ayaori");
    struct Cleanup {
        fs::path file;
        ~Cleanup(){std::error_code ec;fs::remove(file,ec);}
    } cleanup{path};
    CHECK(fs::copy_file("playlist-v11.ayaori",path));
    saveSong(s,path);
    CHECK(readSong(path,&schema)==s && schema==12);
    // Disabled sources, recipients and the port survive a reopen. No VST
    // state, hybrid layer, clip identity or automation is lost in the upgrade.
    inst.enabled=false;
    CHECK(s.activate(3));
    auto& kinu=s.rack.instruments[3];
    kinu.enabled=true;
    kinu.kinu=KinuPresets.back().patch;
    CHECK(s.create({Param::Macro1,4}));
    CHECK(s.activate(4));
    auto binding=std::make_shared<VstBinding>(VstBinding{std::string(32,'a'),std::string(64,'b'),{4,5}});
    s.tracks[4].external.binding=binding;
    saveSong(s,path);
    CHECK(readSong(path,&schema)==s && schema==12);
    s.tracks[15].external.binding=binding;
    CHECK(!s.valid());
    s.tracks[15].external.binding.reset();
    s.tracks[15].externalFx.source.binding=binding;
    CHECK(!s.valid());
    s.tracks[15].externalFx.source.binding.reset();
    inst.kinu=KinuPresets.front().patch;
    CHECK(!s.valid());
    inst.kinu.reset();
    CHECK(s.valid());
    reject([]{(void)Instrument::midiOut(0);});
    reject([]{(void)Instrument::midiOut(257);});
    std::cout<<"v11 -> v12: ports, reordered FX, Kinu, VST state and malformed data\n";
}
void edits() {
    History h;
    const auto initial=h.song;
    auto& s=h.song;
    s.rack.instruments[1]=Instrument::midiOut();
    CHECK(h.commit(initial));
    auto routed=s;
    CHECK(decode(encode(s))==s);
    s.rack.instruments[1].midiPort=256;
    CHECK(h.commit(routed));
    auto changed=s;
    CHECK(s.removeTrack(1) && h.commit(changed));
    CHECK(h.undo() && s==changed && h.undo() && s==routed && h.undo() && s==initial);
    CHECK(h.redo() && s==routed);
    s.rack.instruments[1].midiPort=257;
    CHECK(!h.commit(routed) && s==routed);
    auto fxOnly=initial;
    fxOnly.rack.bus[Master].add(Neptunia{false});
    int schema=0;
    CHECK(decode(encode(fxOnly),&schema)==fxOnly && schema==12);
    std::cout<<"MIDI Out add, redirect, remove, undo/redo; receiver alone persists\n";
}
void silence() {
    auto s=Song::blank();
    CHECK(s.activate(0));
    auto& tr=s.tracks[0];
    tr.name="MIDI Out";
    tr.clips[0].notes.push_back({s.nextId++,0,PPQ,65,112});
    tr.placements[0]={PPQ,3*PPQ};
    auto& inst=s.rack.instruments[0];
    inst=Instrument::midiOut(256);
    for(bool enabled:{false,true})for(bool muted:{false,true}) {
        inst.enabled=enabled;
        tr.mute=muted;
        CHECK(s.valid());
        auto p=compile(s);
        CHECK(p.tones.empty() && p.voices(0,0,p.frames).empty());
        auto silent=[](const auto& audio){return std::all_of(audio.begin(),audio.end(),[](float f){return f==0;});};
        std::array<float,1024> audio{},tap{};
        render(p,0,512,audio.data());
        CHECK(silent(audio));
        audition(p,0,60,100,0,512,audio.data());
        CHECK(silent(audio) && Cue(s,0,60,100).audio.empty());
        renderTrack(p,0,0,512,audio.data());
        CHECK(silent(audio));
        Sampler standalone;
        standalone.prepare(p,0);
        Player player(p);
        tap.fill(1);
        player.render(p,0,512,audio.data(),false,{tap.data()});
        CHECK(silent(audio) && silent(tap) && player.meters().bus[0].left==0);
        // File interchange ignores mute and routing, retaining the notes.
        std::ostringstream data;
        ExportSpec spec;
        spec.encoding=Encoding::Midi1;
        midi::write(data,s,spec,nullptr);
        const auto bytes=data.str();
        auto occurrences=[&](std::string_view event) {
            int n=0;
            for(size_t i=0;(i=bytes.find(event,i))!=bytes.npos;i+=event.size())++n;
            return n;
        };
        CHECK(occurrences(std::string_view("\x90\x41\x70",3))==3);
        CHECK(occurrences(std::string_view("\x80\x41\x00",3))==3);
    }
    s.minimumTicks=0;
    tr.mute=false;
    const auto unique=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto file=std::filesystem::temp_directory_path()/("ayaori-silent-"+unique+".wav");
    ExportSpec mix;
    mix.encoding=Encoding::Pcm16;
    exportSong(s,file,mix);
    auto wav=readWav(file);
    CHECK(std::filesystem::remove(file));
    CHECK(wav && wav->frames()==Rate*3/2);
    CHECK(std::all_of(wav->pcm.begin(),wav->pcm.end(),[](auto v){return v==0;}));
    std::cout<<"No audio on master, tap, cue, audition or WAV; SMF keeps all three repeats\n";
}
} // namespace
int main() { roundtrip(); edits(); silence(); }
