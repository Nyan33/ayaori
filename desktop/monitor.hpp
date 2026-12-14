// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../src/devices/state.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace ui {
// One audio producer, one UI consumer. Bounded transfer of PCM snapshots to
// the analyzer. A busy UI may lose scope samples but never delays playback.
struct Monitor {
    static constexpr int Block=512;
    static constexpr int Buses=ayaori::devices::BusCount;
    static constexpr unsigned Slots=16;
    struct Packet{int bus,frames;float samples[Block*2];};
    static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<int>::is_always_lock_free);
    std::atomic<int> focus{-1};
    std::array<std::atomic<int>,Buses*2> peak{};
    std::array<Packet,Slots> buffer;
    std::atomic<unsigned> head{0},tail{0};
    void push(int bus,std::array<const float*,Buses> taps,int frames) noexcept {
        if(bus<0 || bus>=Buses || !taps[bus] || frames<1 || frames>Block)return;
        for(int i=0;i<Buses;i++)if(taps[i])for(int c=0;c<2;++c){
            float value=0;
            for(int j=0;j<frames;++j)value=std::max(value,std::abs(taps[i][2*j+c]));
            int level=int(std::min(16.f,value)*100000.f+.5f);
            auto& field=peak[i*2+c];
            if(level>field.load(std::memory_order_relaxed))field.store(level,std::memory_order_relaxed);
        }
        auto write=head.load(std::memory_order_relaxed);
        if(write-tail.load(std::memory_order_acquire)>=Slots)return;
        auto& next=buffer[write%Slots];next.bus=bus;next.frames=frames;
        std::copy_n(taps[bus],2*frames,next.samples);
        head.store(write+1,std::memory_order_release);
    }
    template<class Receive> void drain(Receive&& receive){
        auto read=tail.load(std::memory_order_relaxed);
        auto end=head.load(std::memory_order_acquire);
        while(read!=end){receive(buffer[read%Slots]);++read;}
        tail.store(read,std::memory_order_release);
    }
};
}
