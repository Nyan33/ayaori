// SPDX-License-Identifier: GPL-3.0-only
#include "export.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace ayaori;
namespace fs=std::filesystem;
namespace {
#define REQUIRE(x) do{if(!(x))throw std::runtime_error(std::string("MIDI:")+std::to_string(__LINE__)+" " #x);}while(false)
struct Read {
    std::string data;size_t pos=0;
    explicit Read(const fs::path& path){
        std::ifstream in(path,std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
    }
    int number(int count){
        int n=0;
        while(count-->0)n=n*256+uint8_t(data.at(pos++));
        return n;
    }
    int vlq(){
        int n=0;
        for(int i=0;i<4;++i){
            int c=number(1);n=n*128+(c&127);if(c<128)return n;
        }
        throw std::runtime_error("MIDI VLQ overflow");
    }
    void tag(const char* type){REQUIRE(data.substr(pos,4)==type);pos+=4;}
};
struct Result {
    std::map<int,int> tempo;
    std::map<int,std::pair<int,int>> signatures;
    std::vector<int> on[3],off[3];
    std::vector<int> pitch[3];
};
Result inspect(const fs::path& path,int ticks,int one=-1){
    Read file(path);
    file.tag("MThd");REQUIRE(file.number(4)==6 && file.number(2)==1);
    auto tracks=file.number(2);REQUIRE(tracks==(one<0?4:2) && file.number(2)==PPQ);
    Result result;
    for(int i=0;i<tracks;++i){
        file.tag("MTrk");auto length=file.number(4);size_t stop=file.pos+length;
        int now=0,t=one<0?i-1:one;
        bool ended=false,started=false;
        while(file.pos<stop){
            int delta=file.vlq();now+=delta;if(delta)started=false;
            REQUIRE(now<=ticks && !ended);int op=file.number(1);
            if(op==0xff){
                int type=file.number(1),size=file.vlq();
                switch(type){
                case 3:REQUIRE(!now && size);file.pos+=size;break;
                case 0x2f:REQUIRE(now==ticks && !size);ended=true;break;
                case 0x51:REQUIRE(!i && size==3);result.tempo[now]=file.number(3);break;
                case 0x58:{
                    REQUIRE(!i && size==4);int n=file.number(1);int d=1<<file.number(1);
                    REQUIRE(file.number(2)==0x1808);result.signatures[now]={n,d};break;
                }
                default:throw std::runtime_error("Unexpected meta event");
                }
            }else{
                REQUIRE(i!=0 && (op&15)==(t==0?9:t-1));
                int pitch=file.number(1),velocity=file.number(1);REQUIRE(pitch<128 && velocity<128);
                if((op&0xf0)==0x90){
                    REQUIRE(velocity>0);started=true;result.on[t].push_back(now);result.pitch[t].push_back(pitch);
                }else{REQUIRE((op&0xf0)==0x80 && !started);result.off[t].push_back(now);}
            }
        }
        REQUIRE(ended && file.pos==stop);
    }
    REQUIRE(file.pos==file.data.size() && result.tempo.contains(0) && result.signatures.contains(0));
    return result;
}
int run(){
    fs::path path=fs::temp_directory_path()/("ayaori-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mid");
    REQUIRE(!fs::exists(path));
    struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove(p,ec);}}cleanup{path};
    Song song;
    song.meter.set({0,3,4});song.meter.set({8*PPQ,7,8});
    song.tracks[0].clips[0].notes.push_back({song.nextId++,0,PPQ,36,110});
    song.tracks[2].clips[0].notes.push_back({song.nextId++,0,8*PPQ,64,78});
    song.tracks[2].placements[0]={8*PPQ,20*PPQ};song.tracks[2].mute=true;
    song.tracks[2].clips[1].notes.push_back({song.nextId++,0,PPQ,66,71});
    song.tracks[2].clips[1].notes.push_back({song.nextId++,5*PPQ,PPQ,69,101});
    song.create(Tempo);
    song.automation.back().keys={{0,60,false},{317,200,false},{12*PPQ,95,true},{17*PPQ,123,true},{SongTicks,110,true}};
    ExportSpec spec;spec.encoding=Encoding::Midi1;
    exportSong(song,path,spec);
    auto result=inspect(path,SongTicks);
    REQUIRE(result.signatures.size()==2 && result.signatures[0]==std::make_pair(3,4));
    REQUIRE(result.signatures[8*PPQ]==std::make_pair(7,8));
    REQUIRE(result.on[0].size()==1 && result.on[1].empty());
    REQUIRE(result.on[2]==std::vector<int>({0,8*PPQ,16*PPQ,21*PPQ}));
    REQUIRE(result.off[2]==std::vector<int>({8*PPQ,16*PPQ,20*PPQ,22*PPQ}));
    REQUIRE(result.pitch[2]==std::vector<int>({64,64,64,69}));
    // Compare every tick with the engine's integrated tempo, including a
    // short 60 -> 200 ramp, a non-beat breakpoint and two held segments.
    auto map=timeline(song,192000);
    double us=0;int last=0;
    for(int tick=0;tick<SongTicks;++tick){
        if(auto it=result.tempo.find(tick);it!=result.tempo.end())last=it->second;
        REQUIRE(std::abs(us-map.frame(tick)*1000000./192000.)<40.);
        us+=last/double(PPQ);
    }
    spec.source=Bus::Lead;spec.first=9*PPQ;spec.end=19*PPQ;
    exportSong(song,path,spec);
    auto selected=inspect(path,10*PPQ,2);
    REQUIRE(selected.signatures[0]==std::make_pair(7,8));
    REQUIRE(selected.on[2]==std::vector<int>({0,7*PPQ}));
    REQUIRE(selected.off[2]==std::vector<int>({7*PPQ,10*PPQ}));
    spec.source=Bus::Stems;
    try{exportSong(song,path,spec);return 1;}catch(const std::invalid_argument&){}
    REQUIRE(inspect(path,10*PPQ,2).on[2]==selected.on[2]);
    std::puts("MIDI Type 1: tempo drift <40 us, time signatures, aligned clips, clipped notes, no channel bends OK");
    return 0;
}
}
int main(){
    try{return run();}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
