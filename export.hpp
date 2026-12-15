// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <atomic>
#include <filesystem>
#include <functional>
#include <span>
#include <stdexcept>

namespace ayaori {
enum class Encoding { Pcm16, Pcm24, Float32, Midi1 };
// Values 0..MaxTracks-1 select a single stable track index. Never use an
// instrument index as the special "all stems" selector.
enum class Bus { Mix=-1, Drums=0, Bass=1, Lead=2, Stems=MaxTracks };
struct ExportSpec {
    Encoding encoding=Encoding::Pcm24;
    Bus source=Bus::Mix;
    int rate=Rate;
    int channels=2;
    int first=0, end=0; // half-open ticks; zero end resolves to song.endTick(), never loop end
    bool needsRf64(int frames) const noexcept; // per output file, including header and pad
};
struct ExportCancelled:std::runtime_error{
    ExportCancelled():std::runtime_error("Export cancelled"){}
};
struct ExportMonitor {
    std::atomic<int> permille{0};
    std::atomic<bool> cancel{false};
    void report(int value){
        if(cancel.load(std::memory_order_relaxed))throw ExportCancelled{};
        permille.store(value,std::memory_order_relaxed);
    }
};
// UTF-8. The stem label includes the stable track number, never a path.
std::string exportTrackName(const Song&,int track);
std::string stemLabel(const Song&,int track);
// Worker-thread, single-pass fan-out. The consumer sees each selected bus
// once per block (at most 2048 frames), in channel-interleaved source order.
// The span expires on return. No plug-in or render is restarted per format.
using AudioBlockSink=std::function<void(int bus,std::span<const float>)>;
void streamExport(const Song&,ExportSpec,const AudioBlockSink&,ExportMonitor* monitor=nullptr,
                  const ExternalAudio& external={},const ExternalAudio& wet={},const AyAudio& ay={},const devices::ExternalEffectFactory& effects={});
// Control/worker thread only; no file operations in render() or Device::pull().
// A stem destination is exclusively a NEW directory, not an existing file.
void exportSong(const Song&,const std::filesystem::path&,ExportSpec,ExportMonitor* monitor=nullptr,const ExternalAudio& external={},const ExternalAudio& wet={},const AyAudio& ay={},const devices::ExternalEffectFactory& effects={});
}
