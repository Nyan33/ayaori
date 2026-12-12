// SPDX-License-Identifier: GPL-3.0-only
#include "export.hpp"
#include "project.hpp"
#include "atomic_file.hpp"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>

using namespace ayaori;
namespace fs=std::filesystem;
namespace {
#define VERIFY(c) do { if(!(c))throw std::runtime_error(std::string("export:")+std::to_string(__LINE__)+" " #c); }while(false)
struct Scratch {
    fs::path path;
    Scratch(){
        path=fs::temp_directory_path()/("ayaori-export-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        VERIFY(fs::create_directory(path));
    }
    ~Scratch(){std::error_code ec;fs::remove_all(path,ec);}
};
void rejects(auto f){
    try{f();}catch(const std::exception&){return;}
    throw std::runtime_error("Expected failure");
}
std::string bytes(const fs::path& path){
    std::ifstream in(path,std::ios::binary);
    VERIFY(in);
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
uint32_t read(const std::string& data,int pos,int count){
    uint32_t v=0;
    for(int i=0;i<count;++i)v|=uint32_t(uint8_t(data.at(pos+i)))<<(i*8);
    return v;
}
void all(){
    Scratch temp;
    auto song=demo();
    auto dst=temp.path/"mix.wav";
    auto old=temp.path/"old.wav";
    auto stems=temp.path/"tracks";
    ExportSpec spec;
    ExportMonitor monitor;
    spec.encoding=Encoding::Pcm16;
    writeWav(compile(song),old);exportSong(song,dst,spec,&monitor);
    VERIFY(bytes(old)==bytes(dst) && monitor.permille==1000);
    song.master=62;song.tracks[0].balance=83;song.tracks[1].balance=11;
    song.tracks[2].placements[0]={8*PPQ,20*PPQ};song.tracks[1].mute=true;
    song.create(Tempo);
    song.automation.back().keys={{0,142,false},{13*PPQ,76,true},{SongTicks,91,true}};
    song.create({Param::Gain,3});song.automation.back().keys={{0,32,false},{SongTicks,99,true}};
    // A slice starting inside a placed note must not restart its attack.
    spec.first=17*PPQ+62;spec.end=19*PPQ+1;
    auto plan=compile(song);
    auto first=plan.clock.frame(spec.first),frames=plan.clock.frame(spec.end)-first;
    spec.source=Bus::Stems;spec.encoding=Encoding::Float32;
    exportSong(song,stems,spec,&monitor);
    VERIFY(fs::is_directory(stems) && monitor.permille==1000);
    std::vector<float> reference(2*frames),sum(2*frames,0);
    for(int t=0;t<3;++t){
        auto audio=bytes(stems/stemName[t]);
        VERIFY(audio.starts_with("RIFF") && read(audio,4,4)+8==audio.size());
        VERIFY(read(audio,20,2)==3 && read(audio,22,2)==2 && read(audio,24,4)==48000);
        VERIFY(audio.substr(38,4)=="fact" && read(audio,46,4)==uint32_t(frames));
        VERIFY(audio.substr(50,4)=="data" && read(audio,54,4)==uint32_t(8*frames));
        renderTrack(plan,t,first,frames,reference.data());
        for(int i=0;i<2*frames;++i){
            auto sample=std::bit_cast<float>(read(audio,58+4*i,4));
            VERIFY(std::abs(sample-reference[i])<1e-6f);
            if(t==1)VERIFY(sample==0);
            sum[i]+=sample;
        }
    }
    render(plan,first,frames,reference.data());
    for(int i=0;i<2*frames;++i)VERIFY(std::abs(reference[i]-sum[i]*.62f)<1e-6f);
    rejects([&]{exportSong(song,stems,spec);});
    VERIFY(fs::file_size(stems/stemName[2])==size_t(58+8*frames));
    spec.source=Bus::Lead;spec.channels=1;spec.encoding=Encoding::Pcm24;spec.rate=44100;
    auto plan44=compile(song,spec.rate);
    while((plan44.clock.frame(spec.end)-plan44.clock.frame(spec.first))%2==0)++spec.end;
    exportSong(song,dst,spec);
    auto mono=bytes(dst);first=plan44.clock.frame(spec.first);frames=plan44.clock.frame(spec.end)-first;
    VERIFY(read(mono,34,2)==24 && read(mono,22,2)==1 && read(mono,24,4)==44100);
    VERIFY(read(mono,40,4)==uint32_t(frames*3) && mono.size()==size_t(45+frames*3) && !mono.back());
    reference.resize(2*frames);
    renderTrack(plan44,2,first,frames,reference.data());
    for(int i=0;i<frames;++i){
        int v=int(read(mono,44+i*3,3));if(v>=0x800000)v-=0x1000000;
        VERIFY(std::abs(v/8388608.-(reference[i*2]+reference[i*2+1])*.5)<1.e-6);
    }
    for(int rate:{44100,48000,96000})for(int channels:{1,2})for(auto format:{Encoding::Pcm16,Encoding::Pcm24,Encoding::Float32}){
        spec.rate=rate;spec.channels=channels;spec.encoding=format;exportSong(song,dst,spec);
        auto loaded=readWav(dst);
        auto map=timeline(song,rate);
        VERIFY(loaded->rate==rate && loaded->channels==channels);
        VERIFY(loaded->pcm.size()==size_t(channels*(map.frame(spec.end)-map.frame(spec.first))));
    }
    auto protectedAudio=bytes(dst);
    monitor.cancel=true;rejects([&]{exportSong(song,dst,spec,&monitor);});
    rejects([&]{io::writeAtomic(dst,[](std::ostream& out){out<<"incomplete";throw ExportCancelled{};});});
    VERIFY(!fs::exists(temp.path/"mix.wav.saving") && bytes(dst)==protectedAudio);
    spec.first=spec.end;rejects([&]{exportSong(song,dst,spec);});
    spec.first=0;spec.channels=3;rejects([&]{exportSong(song,dst,spec);});
    VERIFY(bytes(dst)==protectedAudio);
}
}
int main(){
    try{all();std::puts("WAVE: 18 format combinations, PCM16 identity, odd padding, aligned stems and cancellation OK");}
    catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
