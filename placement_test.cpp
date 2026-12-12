// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <stdexcept>

using namespace ayaori;
#define check(x) do{if(!(x))throw std::runtime_error("Placement check: " #x);}while(false)
int main(){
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
                      Placement{ClipTicks+Step,Step},Placement{Step,SongTicks+Step}}){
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
