// SPDX-License-Identifier: GPL-3.0-only
#include "export.hpp"
#include "midi.hpp"
#include "src/devices/tests/watch_heap.hpp"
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
    std::vector<int> on[MaxTracks],off[MaxTracks];
    std::vector<int> pitch[MaxTracks];
    std::string name[MaxTracks];
    std::map<int,int> channels;
};
Result inspect(const fs::path& path,int ticks,int one=-1,int count=LegacyTracks){
    Read file(path);
    file.tag("MThd");REQUIRE(file.number(4)==6 && file.number(2)==1);
    auto tracks=file.number(2);REQUIRE(tracks==(one<0?1+count:2) && file.number(2)==PPQ);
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
                case 3:
                    REQUIRE(!now && size);
                    if(i)result.name[t]=file.data.substr(file.pos,size);
                    file.pos+=size;break;
                case 0x2f:REQUIRE(now==ticks && !size);ended=true;break;
                case 0x51:REQUIRE(!i && size==3);result.tempo[now]=file.number(3);break;
                case 0x58:{
                    REQUIRE(!i && size==4);int n=file.number(1);int d=1<<file.number(1);
                    REQUIRE(file.number(2)==0x1808);result.signatures[now]={n,d};break;
                }
                default:throw std::runtime_error("Unexpected meta event");
                }
            }else{
                REQUIRE(i!=0);
                if(result.channels.contains(t))REQUIRE(result.channels.at(t)==(op&15));
                result.channels[t]=op&15;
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
void longMidi(const fs::path& path) {
    constexpr int bar=4*PPQ,late=511*bar;
    auto s=Song::blank(137);
    REQUIRE(s.activate(2));
    s.minimumTicks=0;
    s.cycle={PPQ,2*PPQ};
    auto& t=s.tracks[2];
    t.placements[0]={PPQ,3*PPQ,late};
    t.clips[0].notes.push_back({s.nextId++,Step,PPQ,67,91});
    t.clips[0].notes.push_back({s.nextId++,0,PPQ,64,100});
    t.placements[1]={PPQ,PPQ,128*bar};
    t.clips[1].notes.push_back({s.nextId++,0,PPQ,42,110});
    REQUIRE(s.place(Tempo,0,late+bar,-1));
    s.automation.back().keys={{0,137,true},{128*bar,179,false},{late,70,true},{late+bar,131,true}};
    REQUIRE(s.meter.set({128*bar,7,8}) && s.meter.set({late,5,4}));
    ExportSpec spec{Encoding::Midi1,Bus::Lead};
    exportSong(s,path,spec);
    auto all=inspect(path,late+bar,2);
    REQUIRE(all.on[2]==std::vector<int>({128*bar,late,late+Step,late+PPQ,late+PPQ+Step,late+2*PPQ,late+2*PPQ+Step}));
    REQUIRE(all.pitch[2]==std::vector<int>({42,64,67,64,67,64,67}));
    REQUIRE(all.off[2].back()==late+3*PPQ);
    REQUIRE(all.signatures.at(late)==std::make_pair(5,4));
    const auto clock=timeline(s,192000);
    double maxError=0,time=0;
    int before=0,tempo=0;
    auto it=all.tempo.begin();
    for(int tick=0;tick<=s.endTick();tick+=17) {
        while(it!=all.tempo.end() && it->first<=tick) {
            time+=(it->first-before)*double(tempo)/PPQ;
            before=it->first;
            tempo=it->second;
            ++it;
        }
        const double us=time+(tick-before)*double(tempo)/PPQ;
        maxError=std::max(maxError,std::abs(us-clock.frame(tick)*1000000./192000));
    }
    REQUIRE(maxError<40);
    spec.first=late+Step+20;
    spec.end=late+PPQ+Step;
    exportSong(s,path,spec);
    auto part=inspect(path,spec.end-spec.first,2);
    REQUIRE(part.on[2]==std::vector<int>({0,0,PPQ-Step-20}));
    REQUIRE(part.off[2]==std::vector<int>({PPQ-Step-20,PPQ-Step-20,PPQ-20}));
    REQUIRE(part.signatures.at(0)==std::make_pair(5,4));
    spec.first=1900*bar;spec.end=1901*bar;
    exportSong(s,path,spec);
    auto empty=inspect(path,bar,2);
    REQUIRE(empty.on[2].empty() && empty.tempo.at(0)==std::lround(60000000./131));
    std::printf("MIDI: 512 bars, reordered A/B and clipped sustains; max sampled tempo error %.3f us\n",maxError);

    // Non-seekable output. A complete track must not accumulate on the heap,
    // even with a note at every sixteenth throughout the entire timeline.
    struct Sink final : std::streambuf {
        uint64_t bytes=0;
        int_type overflow(int_type c) override {
            if(!traits_type::eq_int_type(c,traits_type::eof()))++bytes;
            return traits_type::not_eof(c);
        }
        std::streamsize xsputn(const char*,std::streamsize n) override { bytes+=n;return n; }
    } sink;
    std::ostream stream(&sink);
    s.automation.clear();
    t.clips[1].notes.clear();
    t.placements[0]={Step,MaxSongTicks};
    t.clips[0].notes.erase(t.clips[0].notes.begin());
    REQUIRE(s.valid());
    spec={Encoding::Midi1,Bus::Lead};
    allocations=frees=0;allocatedBytes=0;
    watching=true;
    midi::write(stream,s,spec);
    watching=false;
    REQUIRE(stream.good() && sink.bytes>250000 && allocatedBytes<65536);
    exportSong(s,path,spec);
    REQUIRE(fs::file_size(path)==sink.bytes);
    const auto dense=inspect(path,MaxSongTicks,2);
    REQUIRE(dense.on[2].size()==MaxSongTicks/Step && dense.off[2].back()==MaxSongTicks);
    std::printf("MIDI: %zu note pairs streamed to non-seekable output, %zu cumulative C++ heap bytes\n",
                dense.on[2].size(),allocatedBytes);
}
int run(){
    fs::path path=fs::temp_directory_path()/("ayaori-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mid");
    REQUIRE(!fs::exists(path));
    struct Cleanup{fs::path p;~Cleanup(){std::error_code ec;fs::remove(p,ec);}}cleanup{path};
    longMidi(path);
    {
        Song wide;
        auto& lead=wide.tracks[2];
        constexpr int bar=4*PPQ;
        lead.placements[0]={bar*129,bar*129};
        lead.clips[0].notes={{wide.nextId++,0,PPQ,60,101},
                             {wide.nextId++,32*bar,bar,12,100},
                             {wide.nextId++,128*bar,bar,107,99}};
        exportSong(wide,path,{Encoding::Midi1,Bus::Lead});
        auto result=inspect(path,129*bar,2);
        REQUIRE(result.pitch[2]==std::vector<int>({60,12,107}));
        REQUIRE(result.on[2]==std::vector<int>({0,32*bar,128*bar}));
        REQUIRE(result.off[2]==std::vector<int>({PPQ,33*bar,129*bar}));
        std::puts("MIDI keys 60/12/107 at bars 1/33/129 preserved, single source");
    }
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
    REQUIRE(result.channels.at(0)==9 && result.channels.at(2)==1);
    REQUIRE(result.name[0]=="Drums" && result.name[1]=="Bass" && result.name[2]=="Lead");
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
    REQUIRE(selected.channels.at(2)==1);
    REQUIRE(selected.signatures[0]==std::make_pair(7,8));
    REQUIRE(selected.on[2]==std::vector<int>({0,7*PPQ}));
    REQUIRE(selected.off[2]==std::vector<int>({7*PPQ,10*PPQ}));
    spec.source=Bus::Stems;
    try{exportSong(song,path,spec);return 1;}catch(const std::invalid_argument&){}
    REQUIRE(inspect(path,10*PPQ,2).on[2]==selected.on[2]);
    Song many=Song::blank();
    for(int t=0;t<MaxTracks;++t) {
        REQUIRE(many.activate(t));
        auto& tr=many.tracks[t];
        tr.name="Слой "+std::to_string(t+1);
        tr.generator=t==5?0:2;
        tr.clips[0].notes.push_back({many.nextId++,0,PPQ,48+t,108});
    }
    spec={Encoding::Midi1};
    exportSong(many,path,spec);
    auto expanded=inspect(path,SongTicks,-1,MaxTracks);
    std::array<bool,16> used{};
    for(int t=0;t<MaxTracks;++t) {
        const int ch=expanded.channels.at(t);
        REQUIRE(!used[ch]);used[ch]=true;
        REQUIRE(expanded.name[t]==many.tracks[t].name);
        REQUIRE(expanded.pitch[t]==std::vector<int>{48+t});
        REQUIRE(expanded.off[t]==std::vector<int>{PPQ});
    }
    REQUIRE(expanded.channels.at(5)==9);
    spec.source=Bus(MaxTracks-1);
    exportSong(many,path,spec);
    auto finalLane=inspect(path,SongTicks,MaxTracks-1);
    REQUIRE(finalLane.channels.at(MaxTracks-1)==expanded.channels.at(MaxTracks-1));
    for(int t=0;t<MaxTracks;++t)if(t!=3 && t!=MaxTracks-1)REQUIRE(many.removeTrack(t));
    spec.source=Bus::Mix;
    exportSong(many,path,spec);
    auto sparse=inspect(path,SongTicks,-1,2);
    REQUIRE(sparse.name[0]==many.tracks[3].name && sparse.name[1]==many.tracks.back().name);
    REQUIRE(sparse.channels.at(0)==0 && sparse.channels.at(1)==1);
    std::puts("MIDI Type 1: independent 16 channels, named tracks and sparse selection passed");
    std::puts("MIDI Type 1: tempo drift <40 us, time signatures, aligned clips, clipped notes, no channel bends OK");
    return 0;
}
}
int main(){
    try{return run();}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
