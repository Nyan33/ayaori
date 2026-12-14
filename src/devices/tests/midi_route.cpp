// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../player.hpp"
#include "watch_heap.hpp"
#include "check.hpp"
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
int send(Song& song,int t,int port,int tick,int length,int pitch) {
    CHECK(song.activate(t));
    song.rack.instruments[t]=Instrument::midiOut(port);
    const int id=song.nextId++;
    song.tracks[t].clips[0].notes.push_back({id,tick,length,pitch,113});
    return id;
}
void timing(int hz) {
    auto s=Song::blank(131);
    // Deliberately draw the later note first. It must win a chase, even
    // though its id and track are lower than the other voice's.
    const int newer=send(s,0,256,Step,Step,67);
    const int older=send(s,15,256,0,4*Step,60);
    const int other=send(s,1,1,Step,Step,72);
    const int same=send(s,0,256,2*Step,Step,67);
    CHECK(s.create(Tempo));
    s.automation.back().keys.back().value=187;
    auto p=compile(s,hz);
    CHECK(p.tones.empty() && p.midi.steps().size()==8);
    MidiBlock block(p);
    const int a=p.clock.frame(Step),b=p.clock.frame(2*Step),c=p.clock.frame(3*Step);
    block.begin(p,0,256,false,0,true);
    auto e=block.events(256);
    CHECK(e.size()==2 && e[0].kind==MidiKind::Panic);
    CHECK((e[1]==MidiEvent{MidiKind::NoteOn,0,256,15,older,60,113}));
    CHECK(block.events(0).empty() && block.events(257).empty());
    block.begin(p,a-256,256,false,a-256,false);
    CHECK(block.events(256).empty());
    block.begin(p,a-255,256,false,a-255,false);
    e=block.events(256);
    CHECK(e.size()==1 && e.front().offset==255 && e.front().id==newer);
    e=block.events(1);
    CHECK(e.size()==1 && e.front().offset==255 && e.front().id==other);
    CHECK(block.events(2).empty());
    block.begin(p,a+1,7,false,0,true);
    e=block.events(256);
    CHECK(e.size()==3 && e[0].kind==MidiKind::Panic && e[1].id==older && e[2].id==newer);
    CHECK(e[1].offset==0 && e[2].offset==0);
    block.begin(p,b,3,false,b,false);
    e=block.events(256);
    CHECK(e.size()==2 && e[0].id==newer && e[1].id==same);
    CHECK(e[0].kind==MidiKind::NoteOff && e[1].kind==MidiKind::NoteOn);
    CHECK(e[0].offset==0 && e[1].offset==0);
    block.begin(p,c,16,false,c,false);
    e=block.events(256);
    CHECK(e.size()==1 && e.front().kind==MidiKind::NoteOff && e.front().id==same);
    // The later insert must get precisely the same event, not the next
    // control packet. Start-up has no prior loop pass to chase.
    const int delay=neptuniaLatency(hz);
    block.begin(p,a+delay-9,32,false,delay+128,false);
    e=block.events(256,delay);
    CHECK(e.size()==1 && e[0].id==newer && e[0].offset==9);
    CHECK(block.position(delay)==a-9);
    block.begin(p,a+200,17,false,0,true);
    e=block.events(256,delay);
    CHECK(e.size()==1 && e[0].kind==MidiKind::Panic);
    block.begin(p,a+delay+1,32,false,delay-9,false);
    e=block.events(256,delay);
    CHECK(e.size()==3 && e[0].offset==9 && e[2].offset==9 && e[2].id==newer);
    std::cout<<hz<<" Hz: chronological chase, matching ports, edge 255/256, off before on, upstream alignment\n";
}
void muted() {
    auto s=Song::blank();
    const int older=send(s,3,7,0,8*Step,60);
    const int newer=send(s,3,7,Step,3*Step,72);
    s.tracks[3].gain=0;
    s.tracks[3].mute=true;
    auto dry=compile(s);
    CHECK(dry.midi.steps().empty());
    s.tracks[3].mute=false;
    CHECK(s.place({Param::Mute,4},2*Step,3*Step,3));
    CHECK(s.place({Param::Mute,4},3*Step,4*Step,3));
    s.automation[0].keys={{2*Step,1,true},{3*Step,1,true}};
    s.automation[1].keys={{3*Step,0,true},{4*Step,0,true}};
    auto p=compile(s);
    MidiBlock block(p);
    block.begin(p,p.clock.frame(2*Step)-1,32,false,1000,false);
    auto e=block.events(7);
    CHECK(e.size()==2 && e[0].kind==MidiKind::NoteOff && e[1].kind==MidiKind::NoteOff);
    CHECK(e[0].offset==1 && e[1].offset==1);
    block.begin(p,p.clock.frame(3*Step)-3,32,false,1000,false);
    e=block.events(7);
    CHECK(e.size()==2 && e[0].kind==MidiKind::NoteOn && e[1].kind==MidiKind::NoteOn);
    CHECK(e[0].id==older && e[1].id==newer && e[1].offset==3);
    block.begin(p,p.clock.frame(4*Step),32,false,0,true);
    e=block.events(7);
    CHECK(e.size()==2 && e[1].id==older);
    // Resync on disconnect must silence the old destination, even when
    // the new graph has no sender at all.
    s.rack.instruments[3].enabled=false;
    auto off=compile(s);
    block.begin(off,p.clock.frame(3*Step),32,false,0,true);
    e=block.events(7);
    CHECK(e.size()==1 && e.front().kind==MidiKind::Panic && off.midi.steps().empty());
    std::cout<<"Mute closes and rebuilds held chords; disabled MIDI never generates pitches\n";
}
void loops() {
    auto s=Song::blank(200);
    const auto held=send(s,15,256,0,2*Step,55);
    const auto on=send(s,0,256,Step,Step,66);
    // Shortest 8 kHz loop; the downstream insert can be many laps back.
    s.cycle={Step,2*Step};
    const auto p=compile(s,8000);
    const auto range=p.range(true);
    CHECK(range.end-range.first==600);
    MidiBlock block(p);
    const int delay=6*(range.end-range.first)+73;
    block.begin(p,range.first+12,256,true,delay+64,false);
    CHECK(block.position(delay)==range.end-61 && block.contiguous(delay)==61);
    CHECK(block.position(delay,61)==range.first && block.contiguous(delay,61)==195);
    auto e=block.events(256,delay);
    CHECK(e.size()==3 && e.front().kind==MidiKind::Panic && e.front().offset==61);
    CHECK(e[1].id==held && e[1].offset==61 && e[2].id==on && e[2].offset==61);
    block.begin(p,range.first,256,true,delay+4,false);
    e=block.events(256);
    CHECK(e.size()==3 && e[0].offset==0 && e.back().id==on);
    s.cycle={7*PPQ,8*PPQ};
    auto silent=compile(s);
    block.begin(silent,silent.cycleFirst,256,true,42,false);
    e=block.events(256);
    CHECK(e.size()==1 && e[0].kind==MidiKind::Panic);
    std::cout<<"Wrapped absolute tempo clock, short loops, empty loops and mid-block chase\n";
}
void dense() {
    auto s=Song::blank(200);
    for(int t=0;t<MaxTracks;++t) {
        for(int i=0;i<12;++i)send(s,t,256,0,PPQ,60+i);
        CHECK(s.place({Param::Mute,t+1},0,Step,t));
        auto& keys=s.automation.back().keys;
        keys.clear();
        for(int tick=0;tick<=Step;++tick)keys.push_back({tick,tick%2,true});
    }
    const auto p=compile(s,8000);
    MidiBlock block(p);
    int status=0;
    watching=true;
    for(int i=0;i<50;++i) {
        block.begin(p,0,256,false,0,true);
        const auto e=block.events(256);
        // 0..102 tick changes including 192 attacks, one panic.
        if(e.size()!=1+103*12*MaxTracks || e.back().offset!=255)status=1;
        if(block.events(12).size()!=1)status=2;
    }
    watching=false;
    CHECK(!status && allocations==0 && frees==0);
    std::cout<<"192 held notes, 19,776 events + Panic/256 frames, zero new/delete\n";
}
} // namespace
int main() {
    for(int hz:{8000,44100,48000,96000,192000})timing(hz);
    muted();loops();dense();
}
