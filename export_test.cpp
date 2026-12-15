// SPDX-License-Identifier: GPL-3.0-only
#include "export.hpp"
#include "project.hpp"
#include "atomic_file.hpp"
#include "wave_header.hpp"
#include <sstream>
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
void largeWave() {
    // Exercise the real streaming header without writing gigabytes to CI.
    for(auto encoding:{Encoding::Pcm16,Encoding::Pcm24,Encoding::Float32}) {
        const bool fp=encoding==Encoding::Float32;
        const int stride=fp?8:encoding==Encoding::Pcm16?4:6;
        ExportSpec options{encoding,Bus::Mix,96000,2};
        const int maxRiff=(UINT32_MAX-(fp?50:36))/stride;
        for(int frames:{maxRiff,maxRiff+1,8192*96000}) {
            const uint64_t bytes=uint64_t(stride)*frames;
            const bool large=frames>maxRiff;
            VERIFY(options.needsRf64(frames)==large);
            std::ostringstream stream(std::ios::binary);
            io::WaveHeader(options,frames).write(stream);
            auto text=stream.str();
            auto wide=[&](int at){return read(text,at,4)+(uint64_t(read(text,at+4,4))<<32);};
            VERIFY(text.size()==size_t((fp?58:44)+(large?36:0)));
            VERIFY(text.substr(8,4)=="WAVE" && text.substr(text.size()-8,4)=="data");
            if(large) {
                VERIFY(text.starts_with("RF64") && read(text,4,4)==UINT32_MAX);
                VERIFY(text.substr(12,4)=="ds64" && read(text,16,4)==28);
                VERIFY(wide(20)==text.size()-8+bytes && wide(28)==bytes && wide(36)==uint64_t(frames));
                VERIFY(!read(text,44,4) && read(text,int(text.size())-4,4)==UINT32_MAX);
                VERIFY(text.substr(48,4)=="fmt " && read(text,60,4)==96000);
                if(fp)VERIFY(text.substr(74,4)=="fact" && read(text,82,4)==UINT32_MAX);
            } else {
                VERIFY(text.starts_with("RIFF") && read(text,4,4)==bytes+text.size()-8);
                VERIFY(read(text,int(text.size())-4,4)==bytes);
            }
        }
    }
    std::puts("WAVE: RIFF/RF64 transition, ds64 and large 96 kHz frame counts checked");
}
void streamFanOut(){
    auto s=demo();
    ExportSpec spec;spec.source=Bus::Stems;spec.rate=44100;spec.channels=1;spec.first=61;spec.end=PPQ+7;
    const auto clock=timeline(s,spec.rate,spec.end);
    const int frames=clock.frame(spec.end)-clock.frame(spec.first);
    std::array<int,MaxTracks> counts{};int block=0;
    streamExport(s,spec,[&](int bus,std::span<const float> pcm){
        VERIFY(bus>=0 && bus<MaxTracks && s.tracks[bus].active && !pcm.empty() && pcm.size()<=2048);
        counts[bus]+=int(pcm.size());++block;
    });
    VERIFY(block==s.trackCount()*((frames+2047)/2048));
    for(int t=0;t<MaxTracks;++t)VERIFY(counts[t]==(s.tracks[t].active?frames:0));
    spec.source=Bus::Mix;spec.channels=2;
    ExportMonitor monitor;
    rejects([&]{streamExport(s,spec,[&](int bus,std::span<const float> pcm){
        VERIFY(bus==int(Bus::Mix) && pcm.size()==4096);
        monitor.cancel=true;
    },&monitor);});
    VERIFY(monitor.cancel);
    spec.encoding=Encoding::Midi1;rejects([&]{streamExport(s,spec,[](auto,auto){});});
    spec.encoding=Encoding::Pcm24;
    const int limit=int((UINT32_MAX-36)/6);
    VERIFY(!io::WaveHeader(spec,limit).rf64 && io::WaveHeader(spec,limit,128).rf64);
}
void longBounce() {
    Scratch temp;
    constexpr int bar=4*PPQ;
    for(int count:{129,512})for(int rate:{44100,48000}) {
        auto s=Song::blank(125);
        s.minimumTicks=0;
        VERIFY(s.activate(MaxTracks-1));
        const int base=(count-1)*bar;
        auto& row=s.tracks.back();
        row.generator=2;
        row.placements[1]={PPQ,3*PPQ,base};
        row.clips[1].notes.push_back({s.nextId++,0,Step,64,100});
        s.rack.bus[MaxTracks-1].add(devices::Delay{true,true,false,120,2*Step,100,30,0});
        s.rack.bus[devices::Master].add(devices::Utility{true,false,-30});
        s.cycle={PPQ,2*PPQ}; // Does not own the export range.
        VERIFY(s.place(Tempo,0,base+bar,-1));
        s.automation.back().keys.back().value=187;
        VERIFY(s.place({Param::Gain,MaxTracks},base,base+bar,-1));
        s.automation.back().keys.back().value=45;
        VERIFY(s.meter.set({base,7,8}));
        const auto whole=temp.path/"whole.wav",part=temp.path/"part.wav",project=temp.path/"late.ayaori";
        saveSong(s,project);
        const auto restored=readSong(project);
        VERIFY(restored==s && restored.contentTicks()==base+bar);
        const auto clock=timeline(restored,rate);
        ExportSpec options{Encoding::Pcm16,Bus::Mix,rate};
        ExportMonitor progress;
        exportSong(restored,whole,options,&progress);
        const auto frames=clock.frame(base+bar);
        VERIFY(fs::file_size(whole)==44+4ull*frames && progress.permille==1000);
        std::ifstream file(whole,std::ios::binary);
        auto slice=[&](int first,int end) {
            file.seekg(44+4ull*clock.frame(first));
            std::string data(4ull*(clock.frame(end)-clock.frame(first)),'\0');
            VERIFY(file.read(data.data(),std::streamsize(data.size())));
            return data;
        };
        auto empty=slice(PPQ,2*PPQ);
        VERIFY(std::all_of(empty.begin(),empty.end(),[](char c){return !c;}));
        // Start inside a wet return, after its dry note has stopped. A
        // partial render must include the earlier input, not a cold seek.
        options.first=base+2*Step+3;
        options.end=base+3*PPQ+Step;
        exportSong(restored,part,options);
        const auto clip=bytes(part).substr(44);
        VERIFY(clip==slice(options.first,options.end));
        VERIFY(std::any_of(clip.begin(),clip.begin()+2048,[](char c){return c!=0;}));
        // The last attack is well past the end of the original loop.
        const auto last=slice(base+2*PPQ,base+2*PPQ+Step);
        VERIFY(std::any_of(last.begin(),last.end(),[](char c){return c!=0;}));
        std::printf("%d bars, %d Hz: %d streamed frames, late wet range == file slice\n",count,rate,frames);
    }
    Song s=Song::blank();
    s.cycle={1900*bar,1901*bar};
    const auto path=temp.path/"late-silence.wav";
    exportSong(s,path,{Encoding::Pcm16,Bus::Mix,48000,2,s.cycle.first,s.cycle.end});
    VERIFY(fs::file_size(path)==44+4*96000 && s.endTick()==SongTicks);
    ExportSpec invalid{Encoding::Pcm16,Bus::Mix,48000,2,MaxSongTicks-Step,MaxSongTicks+1};
    rejects([&]{exportSong(s,path,invalid);});
    VERIFY(fs::file_size(path)==44+4*96000);
}
void expanded(){
    Scratch temp;
    const auto folder=temp.path/"stems",single=temp.path/"track.wav";
    Song s=Song::blank();
    ExportSpec spec{Encoding::Pcm16,Bus::Stems,48000,2,Step/2,2*Step};
    rejects([&]{exportSong(s,folder,spec);});
    for(int t=0;t<MaxTracks;++t){
        VERIFY(s.activate(t));
        auto& tr=s.tracks[t];
        tr.name=t==3?"../Drums:Lead":"Layer";
        tr.generator=2;
        tr.clips[0].notes.push_back({s.nextId++,0,PPQ,48+t,108});
        s.rack.bus[t].add(devices::Utility{true,false,-10-t});
    }
    s.rack.bus[devices::Master].add(devices::Utility{true,false,-60});
    s.master=0; // the stems must still be audible
    ExportMonitor progress;
    exportSong(s,folder,spec,&progress);
    VERIFY(progress.permille==1000);
    VERIFY(std::distance(fs::directory_iterator(folder),fs::directory_iterator())==MaxTracks);
    VERIFY(fs::exists(folder/"04 .._Drums_Lead.wav"));
    for(int t=0;t<MaxTracks;++t){
        const auto stem=folder/(stemLabel(s,t)+".wav");
        const auto audio=readWav(stem);
        VERIFY(audio->frames()==9000);
        VERIFY(std::any_of(audio->pcm.begin(),audio->pcm.end(),[](auto n){return n!=0;}));
        spec.source=Bus(t);
        exportSong(s,single,spec);
        VERIFY(bytes(stem)==bytes(single));
    }
    spec.source=Bus::Mix;
    exportSong(s,single,spec);
    const auto silent=readWav(single);
    VERIFY(std::all_of(silent->pcm.begin(),silent->pcm.end(),[](auto n){return n==0;}));

    auto sparse=Song::blank();
    constexpr int last=MaxTracks-1;
    VERIFY(sparse.activate(last) && sparse.activate(3));
    auto& track=sparse.tracks[last];
    const auto binding=std::make_shared<VstBinding>(VstBinding{std::string(32,'a'),std::string(64,'b'),{3}});
    track.external.binding=binding;
    track.externalFx.source.binding=binding;
    track.externalFx.mix=50;
    track.gain=100;
    const auto cache=std::make_shared<Sample>(Sample{Rate,2,std::vector<int16_t>(24000,4096)});
    ExternalAudio dry{},wet{};
    dry[last]=cache;
    wet[last]=std::make_shared<Sample>(Sample{Rate,2,std::vector<int16_t>(24000,8192)});
    rejects([&]{exportSong(sparse,single,spec);}); // no instrument cache
    rejects([&]{exportSong(sparse,single,spec,nullptr,dry);}); // no insert cache
    spec.source=Bus(3);
    exportSong(sparse,single,spec); // unrelated missing cache is not a blocker
    spec.source=Bus(2);
    rejects([&]{exportSong(sparse,single,spec);}); // unoccupied track
    spec.source=Bus::Stems;
    const auto pair=temp.path/"pair";
    rejects([&]{exportSong(sparse,pair,spec,nullptr,dry);});
    VERIFY(!fs::exists(pair));
    exportSong(sparse,pair,spec,nullptr,dry,wet);
    VERIFY(std::distance(fs::directory_iterator(pair),fs::directory_iterator())==2);
    const auto processed=readWav(pair/"16 Track 16.wav");
    VERIFY(processed->pcm.front()==quantize(6144.f/32768.f));
    VERIFY(fs::exists(pair/"04 Track 4.wav"));
    std::puts("WAVE: 16 stems match individual bounces, sparse track IDs and cached VST3 Mix OK");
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
    constexpr const char* stemName[]={"01 Drums.wav","02 Bass.wav","03 Lead.wav"};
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
    try{largeWave();streamFanOut();all();expanded();longBounce();std::puts("WAVE: 18 format combinations, PCM16 identity, odd padding, aligned stems and cancellation OK");}
    catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
