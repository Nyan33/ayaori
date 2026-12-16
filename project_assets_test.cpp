// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "project_assets.hpp"
#include "src/devices/native_fields.hpp"
#include <iostream>
#include <stdexcept>

using namespace ayaori;
#define CHECK(x) do {if(!(x))throw std::runtime_error(std::string(#x)+" at "+std::to_string(__LINE__));}while(false)
static void roundTrip(const Song& s){
    CHECK(s.valid());
    const auto text=encode(s);
    auto read=decode(text);CHECK(read==s);CHECK(encode(read)==text);
}
static void reject(std::string text,const std::string& field,const std::string& bad){
    auto pos=text.find(field);CHECK(pos!=text.npos);text.replace(pos,field.size(),bad);
    try{(void)decode(text);}catch(const std::runtime_error&){return;}
    throw std::runtime_error("Malformed asset accepted: "+bad);
}
static void patterns(){
    History h;
    auto& song=h.song;
    auto& tr=song.tracks[1];
    auto& clip=tr.clips[0];
    clip.notes.push_back({song.nextId++,0,PPQ,51,110});
    const auto originalId=clip.id;
    auto before=song;
    CHECK(assets::placePattern(song,originalId,2,0)==0);
    CHECK(h.commit(before));
    CHECK(song.tracks[2].clips[0].notes.front().id!=clip.notes.front().id);
    CHECK(assets::patterns(song).size()==1 && assets::patterns(song).front().uses.size()==2);
    CHECK(compile(song).tones.size()==2);
    CHECK(assets::placePattern(song,originalId,2,0)<0);
    roundTrip(song);
    before=song;
    clip.notes.front().pitch=53;
    clip.notes.front().slides.push_back({Step,Step,56,12,-30,98});
    clip.notes.front().colorGroup=11;
    CHECK(h.commit(before));
    CHECK(song.tracks[2].clips[0].notes[0].slides==clip.notes[0].slides);
    CHECK(song.tracks[2].clips[0].notes[0].pitch==53);
    CHECK(h.undo() && song==before && h.redo());
    before=song;
    CHECK(assets::placePattern(song,originalId,0,0)==0); // target generator cannot support this slide
    CHECK(!h.commit(before) && song==before);
    const auto duplicate=assets::duplicatePattern(song,originalId);
    CHECK(duplicate && duplicate!=originalId);
    CHECK(assets::patterns(song).size()==2 && assets::patterns(song).back().uses.empty());
    CHECK(compile(song).tones.size()==2);
    roundTrip(song);
    const auto wire=encode(song);
    reject(wire,"\"projectAssets\":{\"version\":1","\"projectAssets\":{\"version\":2");
    reject(wire,"\"links\":[[3,3]","\"links\":[[3,9999]");
    reject(wire,"\"links\":[[3,3]","\"links\":[[3,3],[3,3]");
    reject(wire,"\"emptyAudio\":[]","\"emptyAudio\":[2]");
    reject(wire,"\"patterns\":[["+std::to_string(duplicate),"\"patterns\":[[3");
    CHECK(assets::placePattern(song,duplicate,1,ClipTicks)==1);
    song.tracks[1].clips[1].notes.front().pitch=57;
    CHECK(clip.notes[0].pitch==53);
    CHECK(assets::detachPattern(song,1,0) && song.retainedPatterns.empty());
    CHECK(assets::detachPattern(song,2,0) && song.retainedPatterns.size()==1);
    CHECK(assets::patterns(song).back().id==originalId);
    CHECK(compile(song).tones.size()==1);
    roundTrip(song);
    CHECK(assets::deletePattern(song,duplicate));
    CHECK(compile(song).tones.empty());
    CHECK(assets::placePattern(song,originalId,1,PPQ)==0);
    CHECK(song.tracks[1].start(0)==PPQ && clip.notes.front().colorGroup==11);
    CHECK(song.removeTrack(1));
    CHECK(song.retainedPatterns.size()==1);
    roundTrip(song);
    CHECK(assets::deletePattern(song,originalId));
    CHECK(!assets::needed(song));
    roundTrip(song);
}
static void linkedGrowth(){
    History h;
    auto& song=h.song;
    auto& a=song.tracks[1];
    auto& b=song.tracks[2];
    a.clips[0].notes.push_back({song.nextId++,0,PPQ,51,110});
    const auto id=a.clips[0].id;
    CHECK(assets::placePattern(song,id,2,0)==0);
    // Write past the end on a *later* track. The shared source has no
    // "first track" owner and must not lose the new note when duplicated.
    auto before=song;
    b.placements[0].source=b.placements[0].length=2*ClipTicks;
    b.clips[0].notes.push_back({song.nextId++,ClipTicks,PPQ,57,110});
    CHECK(h.commit(before));
    CHECK(assets::patterns(song).front().source==2*ClipTicks);
    CHECK(compile(song).tones.size()==4);
    CHECK(h.undo() && song==before && h.redo());
    roundTrip(song);
    // Explicit trims, independent loop points and neighbouring placements
    // must not be overwritten by further source edits on another track.
    a.placements[0].length=ClipTicks;
    a.clips[1].notes.push_back({song.nextId++,0,PPQ,60,99});
    const auto neighbour=a.clips[1];
    before=song;
    b.placements[0].source=b.placements[0].length=3*ClipTicks;
    b.clips[0].notes.push_back({song.nextId++,2*ClipTicks,PPQ,61,110});
    CHECK(h.commit(before));
    CHECK(a.end(0)==ClipTicks && a.clips[1]==neighbour);
    CHECK(assets::patterns(song).front().source==3*ClipTicks);
    const auto copy=assets::duplicatePattern(song,id);
    CHECK(copy && song.retainedPatterns.back().source==3*ClipTicks);
    CHECK(song.retainedPatterns.back().clip.notes.size()==3);
    CHECK(compile(song).tones.size()==5);
    roundTrip(song);
    for(const bool loop:{false,true}){
        History session;
        auto& current=session.song;
        auto& original=current.tracks[1];
        auto& edited=current.tracks[2];
        original.clips[0].notes.push_back({current.nextId++,0,PPQ,51,110});
        original.clips[1].notes.push_back({current.nextId++,0,PPQ,66,100});
        const int pattern=original.clips[0].id;
        CHECK(assets::placePattern(current,pattern,2,0)==0);
        if(loop)original.placements[0].source=ClipTicks/2;
        auto prior=current;
        edited.placements[0].source=edited.placements[0].length=2*ClipTicks;
        edited.clips[0].notes.push_back({current.nextId++,ClipTicks,PPQ,57,110});
        CHECK(session.commit(prior));
        CHECK(original.end(0)==ClipTicks);
        CHECK(original.placements[0].source==(loop?ClipTicks/2:2*ClipTicks));
        CHECK(compile(current).tones.size()==(loop?5:4));
        CHECK(assets::patterns(current).front().source==2*ClipTicks);
        roundTrip(current);
    }
}
static void curves(){
    auto s=Song::blank();
    s.minimumTicks=0;
    CHECK(s.activate(1));
    const auto key=devices::stripKey(1,devices::Native::Pan);
    const auto pan=s.placeControl(key,*s.control(key),0,PPQ,1);
    const int bpm=s.place(Tempo,0,4*PPQ,1);
    CHECK(pan && bpm);
    CHECK(assets::detachAutomation(s,bpm) && !s.find(Tempo));
    CHECK(assets::detachAutomation(s,pan) && s.automation.empty());
    roundTrip(s);
    CHECK(assets::placeAutomation(s,bpm,PPQ,-1));
    CHECK(s.find(Tempo)->first==PPQ && s.find(Tempo)->end==5*PPQ);
    CHECK(!assets::placeAutomation(s,bpm,2*PPQ,-1));
    CHECK(s.removeTrack(1));
    CHECK(s.retainedAutomation.front().target.key.orphan==pan);
    CHECK(s.activate(1));
    CHECK(assets::placeAutomation(s,pan,PPQ,1));
    CHECK(!s.attached(*s.clipById(pan)));
    roundTrip(s);
    CHECK(assets::deleteAutomation(s,bpm) && assets::deleteAutomation(s,pan));
    CHECK(!assets::needed(s));
}
static void media(){
    auto pcm=std::make_shared<Sample>();
    pcm->rate=48000;pcm->channels=1;pcm->pcm.resize(1024,23);
    Song s;
    auto& tr=s.tracks[1];tr.name="Tape";
    tr.sample={pcm,60,8,965,AudioRegion{Step}};
    tr.sample.region->fades[0]={33,-4,true};
    tr.extraAudio.push_back(tr.sample);
    s.tracks[2].sample=tr.sample.sampler();
    auto list=assets::recordings(s);
    CHECK(list.size()==1 && list[0].clips==2 && list[0].samplers==1);
    CHECK(!assets::deleteAudio(s,pcm));
    CHECK(assets::detachAudio(s,1,0) && s.retainedAudio.empty());
    CHECK(s.removeTrack(2) && s.retainedAudio.empty());
    CHECK(assets::detachAudio(s,1,0) && tr.emptyAudio && tr.active && !tr.sample.data);
    CHECK(s.retainedAudio.size()==1 && s.retainedAudio[0].region->fades[0].duration==33);
    CHECK(s.retainedAudio[0].region->label=="Tape");
    roundTrip(s);
    auto wire=encode(s);
    reject(wire,"\"emptyAudio\":[2]","\"emptyAudio\":[0]");
    reject(wire,"\"emptyAudio\":[2]","\"emptyAudio\":[2,2]");
    reject(wire,"\"audio\":[[60","\"audio\":[[1000");
    CHECK(assets::deleteAudio(s,pcm) && s.retainedAudio.empty());
    roundTrip(s);
}
int main()try{
    auto legacy=readSong("playlist-v11.ayaori");
    CHECK(!assets::needed(legacy) && encode(legacy).find("projectAssets")==std::string::npos);
    roundTrip(legacy);
    auto old17=demo();old17.autoCrossfade=true;
    int version=0;CHECK(decode(encode(old17),&version)==old17 && version==17);
    CHECK(!assets::needed(old17));
    patterns();linkedGrowth();curves();media();
    std::cout<<"Asset migration, linked notes, independent variations, undo, automation, sampler sharing and wire rejection passed.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
