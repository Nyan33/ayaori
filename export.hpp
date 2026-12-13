// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <atomic>
#include <filesystem>
#include <stdexcept>

namespace ayaori {
enum class Encoding { Pcm16, Pcm24, Float32, Midi1 };
enum class Bus { Mix=-1, Drums=0, Bass=1, Lead=2, Stems=3 };
struct ExportSpec {
    Encoding encoding=Encoding::Pcm24;
    Bus source=Bus::Mix;
    int rate=Rate;
    int channels=2;
    int first=0, end=SongTicks; // half-open, in arrangement ticks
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
inline constexpr const char* stemName[]={"01 Drums.wav","02 Bass.wav","03 Lead.wav"};
// Control/worker thread only; no file operations in render() or Device::pull().
// A stem destination is exclusively a NEW directory, not an existing file.
void exportSong(const Song&,const std::filesystem::path&,ExportSpec,ExportMonitor* monitor=nullptr,const ExternalAudio& external={},const ExternalAudio& wet={});
}
