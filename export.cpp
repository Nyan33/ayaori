// SPDX-License-Identifier: GPL-3.0-only
#include "export.hpp"
#include "project.hpp"
#include "wave_header.hpp"
#include "atomic_file.hpp"
#include "midi.hpp"
#include "src/devices/player.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <fstream>
#include <string>
#include <span>

namespace ayaori {
namespace fs=std::filesystem;
bool ExportSpec::needsRf64(int frames) const noexcept {
    return encoding!=Encoding::Midi1 && (channels==1 || channels==2) && frames>0 &&
           io::WaveHeader(*this,frames).rf64;
}
std::string exportTrackName(const Song& song,int track) {
    const auto& tr=song.tracks.at(track);
    if (!tr.name.empty()) return tr.name;
    if (track>=LegacyTracks && tr.generator<0) return "Track "+std::to_string(track+1);
    constexpr std::array names{"Drums","Bass","Lead"};
    return names.at(tr.source(track));
}
std::string stemLabel(const Song& song,int track) {
    std::string label=exportTrackName(song,track);
    // No directory components, Windows-reserved punctuation, or collisions
    // when several instruments share the same name.
    for (char& ch:label)
        if (std::string_view("<>:\"/\\|?*").find(ch)!=std::string_view::npos) ch='_';
    return (track<9 ? "0" : "")+std::to_string(track+1)+" "+label;
}
namespace {
struct Output {std::ostream* stream; int track;};
// Before the first attack, native bus effects start at rest. External PCM
// can contain leading output, and a Kinu chorus has a free-running phase:
// never advance past either source. Do not skip any internal silent gaps,
// where an earlier note could still feed a release or feedback tail.
int coldUntil(const Plan& plan,int latency) noexcept {
    int first=plan.events.empty()?plan.frames:plan.events.front().frame;
    // Scheduled audio has a frame origin, not a synthetic MIDI attack.
    for(int t=0;t<MaxTracks;++t) {
        if(plan.audio[t])first=std::min(first,audioRange(*plan.audio[t]).first);
        const auto& inst=plan.rack.instruments[t];
        if(plan.ayAudio[t] || plan.vstAudio[t] || plan.vstWet[t] ||
           (inst.enabled && inst.kinu && inst.kinu->fx.count))return 0;
    }
    if(first==plan.frames)return first;
    if(!latency)return first;
    // Keep every detector's analysis grid locked to absolute frame zero.
    // The full song and an arbitrary range must prime at the same instant,
    // with enough silent history for all delayed stages and analysis hops.
    const int hop=int(::neptunia::Engine::analysisHopFor(plan.rate));
    const int start=std::max(0,first-latency-2*hop);
    return hop>0 ? start-start%hop : 0;
}
bool needsPreroll(const Plan& plan) noexcept {
    for(const auto& inst:plan.rack.instruments)
        if(inst.enabled && inst.kinu && inst.kinu->fx.count)return true;
    for(const auto& bus:plan.rack.bus)
        for(int i=0;i<bus.count;++i)
            if(bus.entries[i].enabled() && bus.entries[i].mix>0)return true;
    // Native, SF2 and Kinu voices calculate their age at an absolute frame.
    return false;
}
// A single pass serves either the master, one track or all tapped stems.
// This keeps a 16-track export at one render + pre-roll, not 16 full mixes.
void renderBlocks(const Plan& plan,const ExportSpec& opts,ExportMonitor* monitor,const AudioBlockSink& sink) {
    const int first=plan.clock.frame(opts.first),end=opts.end?plan.clock.frame(opts.end):plan.frames;
    devices::Player player(plan);
    const int cold=coldUntil(plan,player.latencyFrames());
    std::array<float,4096> master{},mono{},silence{};
    std::array<float*,MaxTracks> taps{};
    std::vector<std::array<float,4096>> samples;
    if(opts.source==Bus::Stems){
        samples.resize(MaxTracks);
        for(int t=0;t<MaxTracks;++t)if(plan.active[t])taps[t]=samples[t].data();
    }else if(int(opts.source)>=0){
        samples.resize(1);taps[int(opts.source)]=samples.front().data();
    }
    // A partial bounce must include earlier echoes, dynamics and SF2 releases.
    // Prime the independent stream, never the active playback instance.
    const int begin=needsPreroll(plan)?std::min(first,cold):first;
    auto progress=[&](int position){
        if(monitor)monitor->report(int((position-begin)*1000LL/(end-begin)));
    };
    for(int p=begin;p<first;p+=2048){
        progress(p);
        player.render(plan,p,std::min(2048,first-p),master.data());
    }
    for(int p=first;p<end;){
        progress(p);
        const bool quiet=p<cold;
        const int n=std::min(2048,(quiet?std::min(cold,end):end)-p);
        if(!quiet)player.render(plan,p,n,master.data(),false,taps);
        auto push=[&](int bus,const float* stereo){
            const int size=n*opts.channels;
            if(quiet){sink(bus,{silence.data(),size_t(size)});return;}
            if(opts.channels==1){
                for(int i=0;i<n;++i)mono[i]=(stereo[2*i]+stereo[2*i+1])*.5f;
                stereo=mono.data();
            }
            for(int i=0;i<size;++i)
                if(!std::isfinite(stereo[i]))throw std::runtime_error("Non-finite audio in render");
            sink(bus,{stereo,size_t(size)});
        };
        if(opts.source==Bus::Mix)push(int(Bus::Mix),master.data());
        else for(int i=0;i<MaxTracks;++i)if(taps[i])push(i,taps[i]);
        p+=n;
    }
    if(monitor)monitor->report(999);
}
void wave(std::span<const Output> files,const Plan& plan,const ExportSpec& opts,ExportMonitor* monitor) {
    const int first=plan.clock.frame(opts.first),end=opts.end?plan.clock.frame(opts.end):plan.frames;
    const io::WaveHeader header(opts,end-first);
    std::array<std::ostream*,MaxTracks+1> streams{};
    for(auto& file:files){
        header.write(*file.stream);
        streams[file.track+1]=file.stream;
    }
    std::array<char,4096*4> packed{};
    renderBlocks(plan,opts,monitor,[&](int bus,std::span<const float> samples){
        header.pack(samples,packed.data());
        streams[bus+1]->write(packed.data(),std::streamsize(samples.size())*header.bytes);
    });
    if(header.pad)for(const auto& file:files)file.stream->put(0);
}
void stems(const fs::path& folder,const Song& song,const Plan& plan,const ExportSpec& opts,ExportMonitor* monitor){
    if(fs::exists(folder))throw std::runtime_error("Choose a new folder for the stems");
    auto stage=folder;stage+=".saving";
    std::vector<fs::path> paths;
    std::vector<std::ofstream> files(song.trackCount());
    std::vector<Output> outputs;
    for (int track=0;track<MaxTracks;++track) {
        if (!plan.active[track]) continue;
        const auto label=stemLabel(song,track)+".wav";
        paths.push_back(stage/fs::path(std::u8string(label.begin(),label.end())));
        outputs.push_back({&files[outputs.size()],track});
    }
    if(!fs::create_directory(stage))throw std::runtime_error("Staging directory exists");
    try{
        for(std::size_t i=0;i<files.size();++i){
            files[i].exceptions(std::ios::badbit|std::ios::failbit);
            files[i].open(paths[i],std::ios::binary);
        }
        wave(outputs,plan,opts,monitor);
        for(auto& file:files)file.close();
        if(fs::exists(folder))throw std::runtime_error("Stem folder already exists");
        fs::rename(stage,folder);
    }catch(...){
        files.clear(); // close before removing on Windows
        std::error_code ec;
        for(const auto& path:paths)fs::remove(path,ec);
        fs::remove(stage,ec);throw;
    }
}
}
void writeWav(const Plan& plan,const fs::path& path) {
    io::writeAtomic(path,[&](std::ostream& out){
        const Output file{&out,int(Bus::Mix)};
        wave(std::span(&file,1),plan,{Encoding::Pcm16,Bus::Mix,plan.rate,2},nullptr);
    });
}
namespace {
void validateExport(const Song& song,ExportSpec& opts,ExportMonitor* monitor){
    if(!opts.end)opts.end=song.endTick();
    const int bus=int(opts.source);
    if(opts.first<0 || opts.first>=opts.end || opts.end>MaxSongTicks ||
        bus<int(Bus::Mix) || bus>int(Bus::Stems) ||
        (bus>=0 && bus<MaxTracks && !song.tracks[bus].active) ||
        (opts.source==Bus::Stems && !song.trackCount()) ||
        (opts.rate!=44100 && opts.rate!=48000 && opts.rate!=96000) ||
        (opts.channels!=1 && opts.channels!=2) ||
        (opts.encoding!=Encoding::Pcm16 && opts.encoding!=Encoding::Pcm24 && opts.encoding!=Encoding::Float32 && opts.encoding!=Encoding::Midi1))
        throw std::invalid_argument("Invalid export settings");
    if(monitor)monitor->report(0);
}
Plan readyPlan(const Song& song,ExportSpec opts,const ExternalAudio& external,const ExternalAudio& wet,const AyAudio& ay,const devices::ExternalEffectFactory& effects){
    const int bus=int(opts.source);
    if(!effects)for(const auto& chain:song.rack.bus)
        for(int i=0;i<chain.count;++i)
            if(const auto* voice=std::get_if<devices::Neptunia>(&chain.entries[i].settings);
               voice && voice->enabled && !voice->binarySha.empty())
                throw std::runtime_error("Relink the approved external effect before exporting audio.");
    auto plan=compile(song,opts.rate,opts.end);
    plan.externalEffects=effects;
    for(int t=0;t<MaxTracks;++t) {
        if(plan.usesAy[t]){
            if((bus<0 || opts.source==Bus::Stems || bus==t) &&
               (!ay[t] || ay[t]->rate!=opts.rate || ay[t]->frames<plan.frames))
                throw std::runtime_error("Relink and render the AYPLUG instrument before audio export");
            plan.ayAudio[t]=ay[t];
        }
        if(plan.usesVst[t] && (bus<0 || opts.source==Bus::Stems || bus==t) && !external[t])
            throw std::runtime_error("Render the linked VST3 track before audio export");
        if(plan.usesVst[t])plan.vstAudio[t]=external[t];
        if(plan.vstMix[t] && (bus<0 || opts.source==Bus::Stems || bus==t) && !wet[t])
            throw std::runtime_error("Render the linked VST3 effect before audio export");
        if(plan.vstMix[t])plan.vstWet[t]=wet[t];
    }
    return plan;
}
}
void streamExport(const Song& song,ExportSpec opts,const AudioBlockSink& sink,ExportMonitor* monitor,
                  const ExternalAudio& external,const ExternalAudio& wet,const AyAudio& ay,const devices::ExternalEffectFactory& effects){
    validateExport(song,opts,monitor);
    if(!sink || opts.encoding==Encoding::Midi1)throw std::invalid_argument("Invalid audio stream settings");
    auto plan=readyPlan(song,opts,external,wet,ay,effects);
    renderBlocks(plan,opts,monitor,sink);
}
void exportSong(const Song& song,const fs::path& path,ExportSpec opts,ExportMonitor* monitor,const ExternalAudio& external,const ExternalAudio& wet,const AyAudio& ay,const devices::ExternalEffectFactory& effects){
    if(path.filename().empty() || path.filename()=="." || path.filename()=="..")
        throw std::invalid_argument("Invalid export path");
    validateExport(song,opts,monitor);
    const int bus=int(opts.source);
    if(opts.encoding==Encoding::Midi1){
        if(!song.valid() || opts.source==Bus::Stems)throw std::invalid_argument("Invalid MIDI export");
        io::writeAtomic(path,[&](std::ostream& out){
            midi::write(out,song,opts,monitor);
            if(monitor)monitor->report(999);
        });
        if(monitor)monitor->permille.store(1000);
        return;
    }
    auto plan=readyPlan(song,opts,external,wet,ay,effects);
    if(opts.source==Bus::Stems)stems(path,song,plan,opts,monitor);
    else io::writeAtomic(path,[&](std::ostream& out){
        const Output file{&out,bus};
        wave(std::span(&file,1),plan,opts,monitor);
    });
    if(monitor)monitor->permille.store(1000);
}
}
