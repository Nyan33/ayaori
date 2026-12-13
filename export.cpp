// SPDX-License-Identifier: GPL-3.0-only
#include "export.hpp"
#include "atomic_file.hpp"
#include "midi.hpp"
#include "src/devices/player.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <string>

namespace ayaori {
namespace fs=std::filesystem;
namespace {
void wave(std::ostream& out,const Plan& plan,const ExportSpec& opts,int track,int part,ExportMonitor* monitor){
    const int first=plan.clock.frame(opts.first),end=plan.clock.frame(opts.end);
    const int frames=end-first;
    const bool fp=opts.encoding==Encoding::Float32;
    const int bytes=fp?4:opts.encoding==Encoding::Pcm24?3:2;
    const int stride=bytes*opts.channels, dataSize=stride*frames;
    const int pad=dataSize&1;
    auto put=[&](uint32_t x,int n){while(n--){out.put(char(x&0xff));x>>=8;}};
    out<<"RIFF";put((fp?50:36)+dataSize+pad,4);out<<"WAVEfmt ";put(fp?18:16,4);
    put(fp?3:1,2);put(opts.channels,2);put(opts.rate,4);put(opts.rate*stride,4);
    put(stride,2);put(bytes*8,2);
    if(fp){put(0,2);out<<"fact";put(4,4);put(frames,4);}
    out<<"data";put(dataSize,4);
    std::array<float,4096> samples{}, main{};
    devices::Player player(plan);
    std::array<float*,devices::Master> taps{};
    if (track>=0) taps[track]=samples.data();
    // A partial bounce must include earlier echoes, dynamics and SF2 releases.
    // Prime the independent stream, never the active playback instance.
    if (plan.rack!=devices::State{}) {
        for (int p=0;p<first;p+=2048) {
            if (monitor) monitor->report((part*1000)/(opts.source==Bus::Stems ? 3 : 1));
            player.render(plan,p,std::min(2048,first-p),main.data());
        }
    }
    std::array<char,4096*4> packed;
    const int parts=opts.source==Bus::Stems?3:1;
    for(int position=first;position<end;position+=2048){
        if(monitor)monitor->report((part*1000+(position-first)*1000LL/frames)/parts);
        int n=std::min(end-position,2048);
        player.render(plan,position,n,track<0?samples.data():main.data(),false,taps);
        char* dest=packed.data();
        for(int i=0;i<n;++i)for(int c=0;c<opts.channels;++c){
            float v=opts.channels==1?(samples[i*2]+samples[i*2+1])*.5f:samples[i*2+c];
            if(!std::isfinite(v))throw std::runtime_error("Non-finite audio in render");
            uint32_t bits;
            if(fp)bits=std::bit_cast<uint32_t>(v); // preserve unclipped overs for mastering
            else if(bytes==2)bits=uint16_t(quantize(v)); // identical to legacy PCM16 mix
            else bits=uint32_t(std::clamp(std::lround(8388608.*std::clamp(v,-1.f,1.f)),-8388608L,8388607L));
            for(int j=0;j<bytes;++j){*dest++=char(bits&0xff);bits>>=8;}
        }
        out.write(packed.data(),dest-packed.data());
    }
    if(pad)out.put(0);
    if(monitor)monitor->report(std::min(999,(part+1)*1000/parts));
}
void stems(const fs::path& folder,const Plan& plan,const ExportSpec& opts,ExportMonitor* monitor){
    if(fs::exists(folder))throw std::runtime_error("Choose a new folder for the stems");
    auto stage=folder;stage+=".saving";
    if(!fs::create_directory(stage))throw std::runtime_error("Staging directory exists");
    try{
        for(int track=0;track<3;++track){
            std::ofstream out;
            out.exceptions(std::ios::badbit|std::ios::failbit);
            out.open(stage/stemName[track],std::ios::binary);
            wave(out,plan,opts,track,track,monitor);out.close();
        }
        if(fs::exists(folder))throw std::runtime_error("Stem folder already exists");
        fs::rename(stage,folder);
    }catch(...){
        std::error_code ec;
        for(auto name:stemName)fs::remove(stage/name,ec);
        fs::remove(stage,ec);throw;
    }
}
}
void exportSong(const Song& song,const fs::path& path,ExportSpec opts,ExportMonitor* monitor,const ExternalAudio& external,const ExternalAudio& wet){
    if(path.filename().empty() || path.filename()=="." || path.filename()==".." ||
        opts.first<0 || opts.first>=opts.end || opts.end>SongTicks ||
        int(opts.source)<-1 || int(opts.source)>3 ||
        (opts.rate!=44100 && opts.rate!=48000 && opts.rate!=96000) ||
        (opts.channels!=1 && opts.channels!=2) ||
        (opts.encoding!=Encoding::Pcm16 && opts.encoding!=Encoding::Pcm24 && opts.encoding!=Encoding::Float32 && opts.encoding!=Encoding::Midi1))
        throw std::invalid_argument("Invalid export settings");
    if(monitor)monitor->report(0);
    if(opts.encoding==Encoding::Midi1){
        if(!song.valid() || opts.source==Bus::Stems)throw std::invalid_argument("Invalid MIDI export");
        io::writeAtomic(path,[&](std::ostream& out){
            midi::write(out,song,opts);
            if(monitor)monitor->report(999);
        });
        if(monitor)monitor->permille.store(1000);
        return;
    }
    auto plan=compile(song,opts.rate);
    for(int t=0;t<3;++t) {
        const auto bus=int(opts.source);
        if(plan.usesVst[t] && (bus<0 || bus==3 || bus==t) && !external[t])
            throw std::runtime_error("Render the linked VST3 track before audio export");
        if(plan.usesVst[t])plan.vstAudio[t]=external[t];
        if(plan.vstMix[t] && (bus<0 || bus==3 || bus==t) && !wet[t])
            throw std::runtime_error("Render the linked VST3 effect before audio export");
        if(plan.vstMix[t])plan.vstWet[t]=wet[t];
    }
    if(opts.source==Bus::Stems)stems(path,plan,opts,monitor);
    else io::writeAtomic(path,[&](std::ostream& out){wave(out,plan,opts,int(opts.source),0,monitor);});
    if(monitor)monitor->permille.store(1000);
}
}
