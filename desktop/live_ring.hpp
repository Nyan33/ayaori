// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "experiments/vst3-host/live_wire.hpp"
#include <algorithm>
#include <atomic>
#include <limits>

namespace ui {
// One IPC producer, one audio consumer. Only the producer can fill a free
// slot; only the audio callback can move the partially consumed read head.
// A session can be revoked from the UI without resetting either cursor.
class LiveRing {
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    using Packet=ayaori::keys::Packet;
    static constexpr int Frames=ayaori::keys::Frames;
public:
    static constexpr unsigned Capacity=32;
    struct Gains { float left,right; };
    void allow(unsigned session) noexcept { allowed.store(session,std::memory_order_release); }
    unsigned session() const noexcept { return allowed.load(std::memory_order_acquire); }
    unsigned clock() const noexcept { return rendered.load(std::memory_order_relaxed); }
    void expect(unsigned session) noexcept { expected.store(session,std::memory_order_release); }
    // QAudioSink can negotiate a larger device period than requested. The
    // audio reader may split a single request into several DSP batches;
    // size the IPC look-ahead for the whole request, not the inner batch.
    void observeRequest(int frames) noexcept {
        const unsigned packets=unsigned((std::clamp(frames,1,4096)+Frames-1)/Frames);
        if(packets>period.load(std::memory_order_relaxed))period.store(packets,std::memory_order_relaxed);
    }
    void resetPeriod() noexcept {period.store(0,std::memory_order_relaxed);}
    unsigned minimumDepth() const noexcept {return period.load(std::memory_order_relaxed)+2;}
    unsigned misses() const noexcept { return shortPulls.load(std::memory_order_relaxed); }
    unsigned expired() const noexcept { return lateBlocks.load(std::memory_order_relaxed); }
    // Producer only, including when a previously issued pull arrives late.
    unsigned queued() const noexcept {
        return published.load(std::memory_order_relaxed)-consumed.load(std::memory_order_acquire);
    }
    bool push(unsigned session,int track,const Packet& packet,unsigned issued=0,
              unsigned maxAge=std::numeric_limits<unsigned>::max()) noexcept {
        auto write=published.load(std::memory_order_relaxed);
        if(!session || write-consumed.load(std::memory_order_acquire)>=Capacity)return false;
        blocks[write%Capacity]={session,track,issued,maxAge,packet.stereo};
        published.store(write+1,std::memory_order_release);
        return true;
    }
    // Audio only. Snapshot the end so even a runaway producer cannot keep
    // this callback busy. Underrun contributes silence, never stale PCM.
    template<class Gain> int mix(float* out,int frames,Gain gain) noexcept {
        auto read=consumed.load(std::memory_order_relaxed);
        const auto end=published.load(std::memory_order_acquire);
        const auto now=clock();
        int mixed=0;
        while(read!=end && mixed<frames) {
            const auto& block=blocks[read%Capacity];
            const bool accepted=block.session==allowed.load(std::memory_order_acquire);
            if(accepted && !offset && now-block.issued>block.maxAge)
                lateBlocks.fetch_add(1,std::memory_order_relaxed);
            else if(accepted) {
                const auto [l,r]=gain(block.track);
                const int n=std::min(frames-mixed,Frames-offset);
                for(int i=0;i<n;++i) {
                    out[2*(mixed+i)]+=block.pcm[2*(offset+i)]*l;
                    out[2*(mixed+i)+1]+=block.pcm[2*(offset+i)+1]*r;
                }
                mixed+=n;
                offset+=n;
                if(offset<Frames)break;
            }
            offset=0;
            consumed.store(++read,std::memory_order_release);
        }
        const auto current=allowed.load(std::memory_order_acquire);
        if(current && current==expected.load(std::memory_order_acquire) && mixed<frames)
            shortPulls.fetch_add(1,std::memory_order_relaxed);
        rendered.store(now+unsigned(frames),std::memory_order_relaxed);
        return mixed;
    }
private:
    struct Block { unsigned session; int track; unsigned issued,maxAge; std::array<float,Frames*2> pcm; };
    std::array<Block,Capacity> blocks{};
    alignas(64) std::atomic<unsigned> published{};
    alignas(64) std::atomic<unsigned> consumed{};
    int offset=0;
    std::atomic<unsigned> rendered{},shortPulls{},lateBlocks{},period{};
    alignas(64) std::atomic<unsigned> allowed{},expected{};
};
}
