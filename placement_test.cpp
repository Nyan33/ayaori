// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>

using namespace ayaori;
#define check(x) do{if(!(x))throw std::runtime_error("Placement check: " #x);}while(false)
static void nativeInstrument(){
    Song s;
    auto& t=s.tracks[0];
    const auto old=encode(s);
    auto b=std::make_shared<AyBinding>();
    b->id="org.ayaori.probe";b->binarySha.assign(64,'a');b->glide=true;
    b->firstKey=12;b->lastKey=17;b->state={0,1,2,0xff};
    t.ay.binding=b;
    int schema=0;
    check(decode(encode(s),&schema)==s && schema==15);
    auto& notes=t.clips[0].notes;
    notes.push_back({s.nextId++,0,Step,12,64});
    notes.push_back({s.nextId++,0,Step*4,40,90});
    notes.back().slides.push_back({Step,Step*2,42});
    auto text=encode(s);
    check(decode(text,&schema)==s && schema==15);
    for(const auto& [from,to]:std::array<std::pair<std::string,std::string>,6>{
            {{"org.ayaori.probe","../../module"},{"000102ff",""},{"000102ff","fffff"},
             {",1,13,18,",",1,20,18,"},{"\"schema\":15","\"schema\":14"},{"\"ayplug\":[[1","\"ayplug\":[[0"}}}){
        auto bad=text;bad.replace(bad.find(from),from.size(),to);
        bool failed=false;try{(void)decode(bad);}catch(const std::runtime_error&){failed=true;}
        check(failed);
    }
    notes.back().slides[0].pitch=13;check(!s.valid());notes.back().slides[0].pitch=42;
    auto p=compile(s);
    check(p.usesAy[0] && !p.usesVst[0]);
    std::array<float,512> out{};
    render(p,0,256,out.data(),false);
    check(std::all_of(out.begin(),out.end(),[](auto n){return n==0;}));
    auto stem=std::make_shared<AyStem>();
    stem->rate=p.rate;stem->frames=p.frames;
    stem->chunks.push_back({1,{}});stem->chunks.front().pcm[1]=0.5f;
    p.ayAudio[0]=stem;
    render(p,255,3,out.data(),false);
    check(out[0]==0 && out[1]==0 && out[2]==0 && out[3]>0 && out[4]==0 && out[5]==0);
    t.ay={};notes.clear();s.nextId-=2;check(encode(s)==old);
}
static void pianoRange(){
    static_assert(LowestKey==12 && HighestKey==107);
    auto checkWire=[](const Song& song){
        int schema=0;
        auto wire=encode(song);
        check(decode(wire,&schema)==song && schema==14);
        // An older reader's limits stay strict. Rack schema still fits v11.
        wire.replace(wire.find("\"schema\":14"),11,"\"schema\":11");
        bool caught=false;
        try{(void)decode(wire);}catch(const std::runtime_error&){caught=true;}
        check(caught);
    };
    Song s;
    auto& row=s.tracks[2];
    auto& notes=row.clips[0].notes;
    notes.push_back({s.nextId++,0,Step,60,101});
    for(int key=LowestKey;key<=HighestKey;++key){
        notes[0].pitch=key;
        check(s.valid());
        int schema=0;
        check(decode(encode(s),&schema)==s && schema==(key<24 || key>95?14:2));
        if(schema==14)checkWire(s);
    }
    for(int key:{LowestKey-1,HighestKey+1}){notes.front().pitch=key;check(!s.valid());}
    notes.front().pitch=60;
    notes.front().slides={{0,Step,LowestKey}};
    checkWire(s);
    notes.front().slides[0].pitch=HighestKey;
    checkWire(s);
    notes.front().slides.clear();
    row.placements[0]={MaxSongTicks,MaxSongTicks};
    checkWire(s);
    // Cold gaps don't count as voices. Off and re-attack share the same tick.
    const int far=MaxSongTicks-2*Step;
    for(int i=0;i<12;++i){
        notes.push_back({s.nextId++,far,Step,LowestKey+i,83});
        notes.push_back({s.nextId++,far+Step,Step,HighestKey-i,77});
    }
    checkWire(s);
    notes.back().length=2*Step;check(!s.valid());notes.back().length=Step;
    notes.push_back({s.nextId++,far,Step,60,97});check(!s.valid());
    notes.clear();
    for(int i=0;i<MaxNotes;++i)notes.push_back({s.nextId++,i*Step,Step,60,99});
    checkWire(s);
    notes.push_back({s.nextId++,MaxNotes*Step,Step,60,99});check(!s.valid());
    std::puts("C0 to B7, legacy wire rejection, 4096 attacks, 12 voices and last source tick passed");
}
int main(){
    nativeInstrument();
    pianoRange();
    History h;auto& s=h.song;
    auto& track=s.tracks[2];
    track.clips[0].notes={{s.nextId++,0,PPQ,60,90},{s.nextId++,3*PPQ,2*PPQ,64,96},
                          {s.nextId++,7*PPQ,2*PPQ,67,84},{s.nextId++,9*PPQ,PPQ,69,100}};
    track.clips[1].notes={{s.nextId++,0,PPQ,42,110},{s.nextId++,5*PPQ,PPQ,43,100}};
    auto original=s;
    track.placements[0]={8*PPQ,20*PPQ};
    check(h.commit(original));auto looped=s;
    check(h.undo()&&s==original && h.redo()&&s==looped);
    check(s.tracks[2].clips==original.tracks[2].clips);
    check(decode(encode(s))==s);
    auto backup=track.placements[0];
    for(auto invalid:{Placement{0,Step},Placement{Step,0},Placement{1,Step},
                      Placement{MaxSongTicks+Step,Step},Placement{Step,MaxSongTicks+Step}}){
        track.placements[0]=invalid;check(!s.valid());
    }
    track.placements[0]=backup;
    auto p=compile(s);
    check(p.tones.size()==9);
    int attacks=0;
    for(auto& tone:p.tones){
        if(tone.pitch==60){check(tone.first==p.clock.frame(attacks*8*PPQ));++attacks;}
        if(tone.pitch==67)check(tone.end-tone.first==p.clock.frame(PPQ));
        if(tone.first==p.clock.frame(19*PPQ))check(tone.end==p.clock.frame(20*PPQ));
        check(tone.pitch!=42 && tone.pitch!=69);
    }
    check(attacks==3 && p.tones.back().first==p.clock.frame(21*PPQ));
    std::vector<float> a(2*p.frames),b(a.size());
    render(p,0,p.frames,a.data());
    for(int t=0;t<p.frames;t+=197)render(p,t,std::min(197,p.frames-t),b.data()+t*2);
    check(a==b);
    for(int beat:{8,16})check(std::equal(a.begin(),a.begin()+2*p.clock.frame(3*PPQ),
                                        a.begin()+2*p.clock.frame(beat*PPQ)));
    track.clips[0].notes[0].pitch=66;
    auto next=compile(s);
    check(std::count_if(next.tones.begin(),next.tones.end(),[](auto n){return n.pitch==66;})==3);
    check(track.clips[1]==original.tracks[2].clips[1]);
    track.placements[0].length=8*PPQ;
    auto revealed=compile(s);
    check(std::any_of(revealed.tones.begin(),revealed.tones.end(),[](auto n){return n.pitch==42;}));
    track.placements[0]={6*PPQ,15*PPQ};
    s.meter.set({0,6,8});s.meter.set({9*PPQ,5,4});
    check(s.create(Tempo));s.automation[0].keys={{0,120,false},{SongTicks,179,false}};
    auto odd=compile(s,44100);
    for(int beat:{0,6,12})check(std::any_of(odd.tones.begin(),odd.tones.end(),[&](auto n){
        return n.first==odd.clock.frame(beat*PPQ) && n.pitch==66;
    }));
    auto path=std::filesystem::current_path()/"loops-test.wav";
    writeWav(p,path);
    std::ifstream in(path,std::ios::binary);in.seekg(44);
    std::vector<unsigned char> data(2*a.size());
    check(bool(in.read(reinterpret_cast<char*>(data.data()),std::streamsize(data.size()))));
    for(size_t i=0;i<a.size();++i)check((data[2*i]|(int(data[2*i+1])<<8))==uint16_t(quantize(a[i])));
    in.close();std::filesystem::remove(path);
    std::puts("2+2+1 bars: clipped tail, shared edits, independent B, undo, meter, tempo, exact WAV OK");
}
