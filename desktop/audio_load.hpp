// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace ui {
// Playback budget, not system CPU usage. One producer (the QAudioSink
// reader) and a UI observer. Never log, queue a signal or retain a buffer
// on the audio thread. The two measurements and missed budgets are one
// coherent snapshot even when the editor redraws during a callback.
class AudioLoad {
    using Word=std::uint64_t;
    static_assert(std::atomic<Word>::is_always_lock_free);
    static_assert(std::atomic<std::int64_t>::is_always_lock_free);
    static constexpr int bits=20;  // 0.01% resolution, up to 10,485%
    static constexpr Word mask=(Word{1}<<bits)-1;
    static constexpr Word maxMiss=(Word{1}<<(64-bits*2))-1;
    static constexpr std::int64_t stale=500'000'000;  // No fresh blocks for half a second.
    std::atomic<Word> published{};
    std::atomic<std::int64_t> stamp{};
    double mean{},peak{};
    Word late{};
    std::int64_t previous{};

    static Word encode(double value) noexcept {
        return Word(std::min(value*10'000.+.5,double(mask)));
    }
public:
    using Clock=std::chrono::steady_clock;
    struct Reading {
        double average{},peak{};  // Percent, may exceed 100
        unsigned late{};
        bool active{};
    };
    static std::int64_t now() noexcept {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
    }

    // Only the producer, or the owner after the sink has stopped.
    void idle() noexcept {
        if(previous)stamp.store(0,std::memory_order_release);
        previous=0;
    }
    void submit(std::int64_t start,std::int64_t end,int frames,int rate) noexcept {
        if(frames<=0 || rate<=0 || end<start)return;
        const double seconds=double(frames)/rate;
        const double fraction=double(end-start)*1.e-9/seconds;
        if(!previous || start-previous>stale){
            mean=peak=fraction;
            late=0;
        }else{
            // Half-second, time-weighted smoothing. Tiny device reads
            // must not have the same influence as a long buffer.
            mean+=(fraction-mean)*(seconds/(.5+seconds));
            peak=std::max(peak,fraction);
        }
        if(fraction>1.0 && late<maxMiss)++late;
        previous=end;
        published.store(encode(mean) | (encode(peak)<<bits) | (late<<(bits*2)),std::memory_order_relaxed);
        stamp.store(end,std::memory_order_release);
    }
    Reading read(std::int64_t at=now()) const noexcept {
        const auto end=stamp.load(std::memory_order_acquire);
        if(!end || at-end>stale)return {};
        const auto value=published.load(std::memory_order_relaxed);
        return {double(value&mask)/100.,double((value>>bits)&mask)/100.,
                unsigned(value>>(bits*2)),true};
    }
};
}
