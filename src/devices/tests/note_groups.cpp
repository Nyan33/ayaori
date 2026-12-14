// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../../../midi.hpp"
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace ayaori;
using namespace ayaori::devices;
namespace {
constexpr int bar=4*PPQ;
Song melody(){
    Song s=Song::blank(120);
    CHECK(s.activate(2));
    return s;
}
Note attack(Song& s,int pitch,int group,int t=0,int duration=bar,int velocity=96){
    Note n{s.nextId++,t,duration,pitch,velocity};
    n.colorGroup=group;
    return n;
}
Note glide(Song& s,int pitch,int group,int t=PPQ,int duration=PPQ,int level=96,int pan=0,int fine=0){
    auto n=attack(s,pitch,group,t,duration,level);
    n.slideNote=true;n.pan=pan;n.fine=fine;
    return n;
}
auto& notes(Song& s,int slot=0){return s.tracks[2].clips[slot].notes;}
void closeTo(double a,double b){CHECK(std::abs(a-b)<1e-8);}
void reaches(const Tone& tone,int pitch,int level,int pan,int fine=0){
    CHECK(tone.glide && !tone.glide->segments.empty());
    const auto& segment=tone.glide->segments.back();
    closeTo(segment.ratioEnd,std::exp2((pitch-tone.pitch+fine/100.)/12.));
    closeTo(segment.endMix.volume*tone.velocity,level);
    closeTo(segment.endMix.pan*100,pan);
}
std::vector<float> render(const Song& s,int rate){
    const int frames=rate*2;
    Stream stream(s,rate);
    std::vector<float> x(frames*2);
    stream.render(0,frames,x.data());
    for(int pos:{rate/2-13,rate*3/4,rate+7}){
        std::vector<float> block(2*257);
        stream.render(pos,257,block.data());
        CHECK(std::equal(block.begin(),block.end(),x.begin()+2*pos));
    }
    return x;
}
std::string midiBytes(const Song& s){
    std::ostringstream stream;
    ExportSpec spec;spec.encoding=Encoding::Midi1;
    midi::write(stream,s,spec,nullptr);
    return stream.str();
}
void independent(){
    auto s=melody();
    notes(s)={attack(s,48,1),attack(s,60,15,0,bar,74),
              glide(s,52,1,PPQ,PPQ,44,-68,11),glide(s,55,15,PPQ,PPQ,124,83,-4)};
    CHECK(s.valid());
    const auto plan=compile(s);
    CHECK(plan.events.size()==4 && plan.tones.size()==2);
    for(const auto& note:plan.tones){
        if(note.pitch==48)reaches(note,52,44,-68,11);
        else{CHECK(note.pitch==60);reaches(note,55,124,83,-4);}
    }
    // A reference score has hand-written attached slides. No group machinery
    // should run in it. Compare physical PCM, not just decoded structures.
    auto reference=melody();
    notes(reference)={attack(reference,48,0),attack(reference,60,0,0,bar,74)};
    notes(reference)[0].slides={{PPQ,PPQ,52,11,-68,44}};
    notes(reference)[1].slides={{PPQ,PPQ,55,-4,83,124}};
    CHECK(reference.valid());
    CHECK(midiBytes(s)==midiBytes(reference));
    int schema=0;
    const auto roundtrip=decode(encode(s),&schema);
    CHECK(schema==17 && roundtrip==s && encode(roundtrip)==encode(s));
    for(int rate:{44100,48000,96000}){
        const auto expected=render(reference,rate);
        CHECK(std::any_of(expected.begin(),expected.end(),[](float v){return std::abs(v)>.001f;}));
        CHECK(render(roundtrip,rate)==expected);
    }
    // Doubling at unison still keeps two independently addressed voices.
    notes(s)[1].pitch=48;
    auto unison=compile(s);
    CHECK(unison.tones.size()==2 && unison.events.size()==4);
    for(const auto& n:unison.tones)
        if(n.velocity==74)reaches(n,55,124,83,-4);else reaches(n,52,44,-68,11);
    std::cout<<"Different groups, opposite bends, independent pan/level, 2 attacks, 3 rates, seek and MIDI passed\n";
}
void chordsAndGaps(){
    auto s=melody();
    // Event order is intentionally unrelated to timing. Two touching slide
    // ranges are legal, and the second uses the first one's destination.
    notes(s)={glide(s,64,5,PPQ,PPQ),attack(s,48,5),attack(s,55,5),
              attack(s,72,5,0,PPQ),attack(s,60,8),glide(s,62,5,2*PPQ,PPQ)};
    const auto plan=compile(s);
    CHECK(plan.events.size()==8 && plan.tones.size()==4);
    for(const auto& n:plan.tones){
        if(n.pitch==72 || n.pitch==60){CHECK(!n.glide);continue;}
        reaches(n,n.pitch+7,96,0);
        CHECK(n.glide->segments.size()==2);
        closeTo(n.glide->segments.front().ratioEnd,std::exp2(9./12));
    }
    // A held voice due to end exactly at the slide onset was not targeted.
    notes(s).push_back(glide(s,72,5,3*PPQ-Step,2*Step));
    CHECK(!s.valid());notes(s).pop_back();
    notes(s)[1].slides.push_back({PPQ,PPQ,60});
    CHECK(!s.valid());notes(s)[1].slides.clear();
    notes(s)[1].pitch=LowestKey;
    notes(s)[0].pitch=LowestKey;
    CHECK(!s.valid()); // transposing the chord below available keys
    auto rest=melody();
    notes(rest)={glide(rest,59,3),glide(rest,57,4)};
    CHECK(rest.valid() && decode(encode(rest))==rest);
    auto empty=compile(rest);
    CHECK(empty.events.empty() && empty.tones.empty());
    const auto silence=render(rest,48000);
    CHECK(std::all_of(silence.begin(),silence.end(),[](float v){return v==0;}));
    auto dense=melody();
    for(int i=0;i<12;++i)notes(dense).push_back(attack(dense,48+i,i));
    for(int i=0;i<16;++i)notes(dense).push_back(glide(dense,56+i,i));
    CHECK(dense.valid() && compile(dense).tones.size()==12);
    notes(dense).push_back(attack(dense,61,15));CHECK(!dense.valid());
    std::cout<<"Unordered chords, half-open ranges, target-only silence and 12 real voices passed\n";
}
void placement(){
    auto s=melody();
    auto& track=s.tracks[2];
    track.placements[0]={bar,bar+3*PPQ,-1};
    notes(s)={attack(s,60,4),glide(s,72,4,2*PPQ,4*PPQ)};
    CHECK(s.valid());
    int hits=0;
    forEachPlacedNote(s,2,[&](const Note& n,int tick,int duration){
        CHECK(!n.slideNote && n.pitch==60);
        CHECK((tick==0 && duration==bar) || (tick==bar && duration==3*PPQ));
        ++hits;
    });
    CHECK(hits==2);
    auto checkTrimmedBend=[](const Plan& p){
        CHECK(p.events.size()==4 && p.tones.size()==2);
        for(const auto& n:p.tones){
            const auto& g=n.glide;
            CHECK(g && g->segments.size()==1);
            // The original duration, not a rescaled "finish early" target.
            closeTo(g->segments[0].ratioEnd,std::exp2(n.first==0?.5:.25));
        }
    };
    checkTrimmedBend(compile(decode(encode(s))));
    // A suppresses only the first quarter of B. B's hidden high note must
    // not redirect the lower voice; the next repeat is an intact chord.
    notes(s).clear();
    track.placements[0]={ClipTicks,ClipTicks+PPQ,-1};
    track.placements[1]={bar,2*bar,-1};
    notes(s,1)={attack(s,60,2),attack(s,48,2,PPQ,3*PPQ),glide(s,55,2,2*PPQ,PPQ)};
    CHECK(s.valid());
    const auto p=compile(decode(encode(s)));
    CHECK(p.events.size()==6 && p.tones.size()==3);
    for(auto& n:p.tones){
        const bool first=n.first<p.clock.frame(ClipTicks+bar);
        if(first){CHECK(n.pitch==48);reaches(n,55,96,0);}
        else reaches(n,n.pitch-5,96,0);
    }
    std::cout<<"Source and placement cuts preserve the slope; A-before-B hiding and repeats passed\n";
}
void boundsAndHistory(){
    History h;h.song=melody();
    auto& s=h.song;
    notes(s)={attack(s,61,3,0,96*Step)};
    for(int i=0;i<MaxSlides;++i)notes(s).push_back(glide(s,62+(i%2),3,(i+1)*Step,Step));
    CHECK(s.valid());
    notes(s).push_back(glide(s,62,3,(MaxSlides+1)*Step,Step));
    CHECK(!s.valid());
    notes(s).pop_back();
    auto& p=s.tracks[2].placements[0];p={96*Step,MaxSongTicks,-1};
    CHECK(s.valid() && s.withinRenderBudget());
    int voices=0;
    forEachPlacedNote(s,2,[&](const Note& n,int,int){
        CHECK(!n.slideNote && n.slides.size()==MaxSlides);
        ++voices;
    });
    CHECK(voices==(MaxSongTicks-1)/(96*Step)+1);
    p={96*Step,96*Step,-1};
    const auto before=encode(s);
    h.song.duplicate(2,0);
    CHECK(h.commit(decode(before)));
    const auto doubled=encode(h.song);
    CHECK(h.song.tracks[2].clips[1].notes.front().colorGroup==3);
    CHECK(h.song.tracks[2].clips[1].notes.back().slideNote);
    CHECK(h.undo() && encode(h.song)==before && h.redo() && encode(h.song)==doubled);
    auto packed=melody();
    for(int i=0;i<MaxNotes;++i)notes(packed).push_back(glide(packed,48,i%16,i*Step,Step));
    packed.tracks[2].placements[0]={MaxNotes*Step,MaxSongTicks,-1};
    CHECK(packed.valid() && decode(encode(packed))==packed);
    CHECK(compile(packed).tones.empty());
    auto overloaded=Song::blank();
    for(int t=1;t<MaxTracks;++t){
        CHECK(overloaded.activate(t));
        overloaded.tracks[t].generator=2;
        auto& clip=overloaded.tracks[t].clips[0];
        overloaded.tracks[t].placements[0]={Step,MaxSongTicks,-1};
        for(int i=0;i<12;++i)clip.notes.push_back(attack(overloaded,48+i,1,0,Step));
        clip.notes.push_back(glide(overloaded,60,1,0,Step));
    }
    CHECK(!overloaded.withinRenderBudget() && !overloaded.valid());
    reject([&]{(void)compile(overloaded);});
    std::cout<<"Limits, dense sparse projection, duplicate/undo and budget rejection passed\n";
}
void wire(){
    int schema=0;
    auto s=melody();
    notes(s)={attack(s,48,0),glide(s,52,0,PPQ,PPQ,0)};
    CHECK(s.valid());
    const auto id=std::to_string(notes(s)[1].id);
    const auto row="["+id+",0,1]";
    const auto data=encode(s);
    const std::string start="\"noteGroups\":{\"version\":1,\"notes\":[";
    const auto whole=start+row+"]}";
    CHECK(data.find(whole)!=data.npos && decode(data,&schema)==s && schema==17);
    reaches(compile(s).tones.at(0),52,0,0);
    auto malformed=[&](const std::string& before,const std::string& replacement){
        auto bad=data;
        const auto at=bad.find(before);
        CHECK(at!=bad.npos);bad.replace(at,before.size(),replacement);
        reject([&]{(void)decode(bad);});
    };
    malformed(start,"\"noteGroups\":{\"version\":2,\"notes\":[");
    malformed(whole,whole+","+whole);
    malformed(whole,"");malformed(whole,"\"mystery\":[]");
    malformed(whole,start+"]}");
    malformed(whole,start+row+","+row+"]}");
    malformed(whole,start+"[0,0,1]]}");
    malformed(whole,start+"[2147483647,0,1]]}");
    malformed(whole,start+"["+id+",16,1]]}");
    malformed(whole,start+"["+id+",0,0]]}");
    malformed(whole,start+"["+id+",1,0]]}"); // velocity 0 invalid for an attack
    malformed(whole,start+"["+id+",0,2]]}");
    malformed(whole,start+"["+id+",0,1],["+std::to_string(notes(s)[0].id)+",3,0]]}");
    malformed("\"schema\":17","\"schema\":16");
    malformed("\"schema\":17","\"schema\":18");
    reject([&]{(void)decode(data+"extra");});
    reject([&]{(void)decode(data.substr(0,data.find(whole)+whole.size()-1));});
    auto invalid=s;notes(invalid)[1].slideNote=false;CHECK(!invalid.valid());
    notes(invalid)[1].velocity=1;notes(invalid)[1].colorGroup=-1;CHECK(!invalid.valid());
    notes(invalid)[1].colorGroup=16;CHECK(!invalid.valid());
    // Copy/duplicate can scramble numerical IDs; source order remains canonical.
    notes(s)[0].colorGroup=3;
    std::swap(notes(s)[0],notes(s)[1]);
    CHECK(decode(encode(s))==s);
    std::cout<<"Canonical sparse v17 note groups, malformed rows, zero-level target and nonmonotone IDs passed\n";
}
std::string fixture(const char* name){
    std::ifstream file(name,std::ios::binary);
    CHECK(file);
    std::string bytes{std::istreambuf_iterator<char>(file),{}};
    for(size_t p=0; (p=bytes.find("\r\n",p))!=bytes.npos; ++p)bytes.erase(p,1);
    return bytes;
}
void compatibility(){
    int schema=0;
    const auto oldBytes=fixture("ayplug-v15.ayaori");
    auto s=decode(oldBytes,&schema);
    CHECK(schema==15 && encode(s)==oldBytes);
    s.rack.routing.groups.front().name="Pre-Master";
    CHECK(s.rack.routing.connect(2,FirstBus,true));
    s.rack.routing.masterPan=14;
    const auto v16=encode(s);
    CHECK(v16==fixture("ayplug-v16.ayaori"));
    CHECK(decode(v16,&schema)==s && schema==16);
    notes(s)[0].colorGroup=8;
    CHECK(decode(encode(s),&schema)==s && schema==17);
    notes(s)[0].colorGroup=0;
    CHECK(encode(s)==v16);
    auto ay=std::make_shared<AyBinding>(*s.tracks[2].ay.binding);
    ay->firstKey=12;ay->lastKey=17;ay->glide=true;s.tracks[2].ay.binding=ay;
    notes(s).clear();
    notes(s)={attack(s,12,0),attack(s,64,0),glide(s,69,0)};
    CHECK(s.valid() && decode(encode(s))==s);
    int commands=0,sounded=0;
    forEachPlacedNote(s,2,[&](const Note& n,int,int){
        if(n.pitch==12){CHECK(n.slides.empty());++commands;return;}
        CHECK(n.pitch==64 && n.slides.size()==1 && n.slides[0].pitch==69);
        CHECK(!n.slides[0].fine && !n.slides[0].pan && !n.slides[0].volume);
        ++sounded;
    });
    CHECK(commands==1 && sounded==1);
    notes(s)[2].pitch=12;CHECK(!s.valid());
    notes(s)[2].pitch=69;notes(s)[2].pan=4;CHECK(!s.valid());
    notes(s)[2].pan=0;ay->glide=false;CHECK(!s.valid());
    notes(s).pop_back();CHECK(s.valid());
    // Real v16 exports from before the extension. Replace attached
    // expression by grouped targets and compare both audible channels.
    const auto prior=fixture("routed-v16.ayaori");
    auto routed=decode(prior,&schema);
    CHECK(schema==16 && encode(routed)==prior);
    auto colored=routed;
    auto& phrase=notes(colored);
    CHECK(phrase.size()==2 && phrase[0].slides.size()==1 && phrase[1].slides.size()==1);
    phrase[0].slides.clear();phrase[0].colorGroup=2;
    phrase[1].slides.clear();phrase[1].colorGroup=15;
    phrase.push_back(glide(colored,52,2,PPQ,PPQ,64,-70,10));
    phrase.push_back(glide(colored,55,15,PPQ,PPQ,108,84,-7));
    const auto after=decode(encode(colored),&schema);
    CHECK(schema==17 && after==colored && after.rack==routed.rack);
    CHECK(render(routed,48000)==render(after,48000));
    auto drum=Song::blank();CHECK(drum.activate(0));
    drum.tracks[0].clips[0].notes.push_back(glide(drum,48,0));
    CHECK(!drum.valid());
    drum.tracks[0].clips[0].notes[0].slideNote=false;
    drum.tracks[0].clips[0].notes[0].colorGroup=13;
    CHECK(drum.valid() && decode(encode(drum))==drum);
    std::cout<<"Legacy v15, routed v16, note groups + AyPlug v17 and unsupported capability guards passed\n";
}
}
int main(){
    independent();
    chordsAndGaps();
    placement();
    wire();
    compatibility();
    boundsAndHistory();
}
