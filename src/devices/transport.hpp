// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "player.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

namespace ayaori::devices {

// One control-thread producer and one audio consumer. Only the producer
// constructs, coalesces and frees resources (including the last large bank).
// Destroy after stopping and joining the audio backend.
class Transport final {
    template<class Item> struct Slot {
        static_assert(std::atomic<Item*>::is_always_lock_free);
        std::atomic<Item*> pending{}, retired{};
        Item* live{}; // single audio reader
        ~Slot() { delete live; collect(); delete pending.load(); }
        void collect() { delete retired.exchange(nullptr); }
        void publish(std::unique_ptr<Item> p) {
            collect();
            delete pending.exchange(p.release());
        }
        template<class F> void accept(F prepare) noexcept {
            if (retired.load()) return;
            if (auto* p = pending.exchange(nullptr)) {
                prepare(live,*p);
                retired.store(live);
                live = p;
            }
        }
    };
    static_assert(std::atomic<int>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);
    Slot<Stream> stream;
    Slot<Cue> cue;
    const int rate;
    int pos{}, age{};
    std::atomic<bool> run{}, repeat{true};
    std::atomic<int> seek{-1},head{};
    // Bounded SPSC: skip a meter update when the display is stalled. Never
    // stall the renderer. The UI drains all pending peaks in one refresh.
    static constexpr int Capacity = 128;
    std::array<Meters,Capacity> queue{};
    std::atomic<int> write{},read{};
    void post(const Meters& value) noexcept {
        int i = write.load(std::memory_order_relaxed);
        int next = (i+1)%Capacity;
        if (next == read.load(std::memory_order_acquire)) return;
        queue[i] = value;
        write.store(next,std::memory_order_release);
    }
public:
    explicit Transport(int sampleRate = Rate) : rate(sampleRate), age(rate) {}
    void publish(const Song& song) { stream.publish(std::make_unique<Stream>(song,rate)); }
    void hit(const Song& song, int bus, int key, int velocity) {
        cue.publish(std::make_unique<Cue>(song,bus,key,velocity,rate));
    }
    void collect() { stream.collect(); cue.collect(); }
    void play() noexcept { run.store(true); }
    void pause() noexcept { run.store(false); } // Keep playhead and effect memories.
    void setLoop(bool value) noexcept { repeat.store(value); }
    bool loops() const noexcept { return repeat.load(); }
    void stop() noexcept { run.store(false); seek.store(0); }
    void jump(int tick) noexcept { seek.store(std::clamp(tick,0,SongTicks-1)); }
    bool playing() const noexcept { return run.load(); }
    int tick() const noexcept { return head.load(); }
    Meters meters() noexcept {
        Meters peaks;
        int i=read.load(std::memory_order_relaxed);
        const int end=write.load(std::memory_order_acquire);
        while (i!=end) {
            const auto& item = queue[i];
            for (int t=0;t<=Master;++t) {
                auto& a=peaks.bus[t];
                const auto& b=item.bus[t];
                a.left=std::max(a.left,b.left);
                a.right=std::max(a.right,b.right);
                a.reductionDb=std::max(a.reductionDb,b.reductionDb);
                a.limitDb=std::max(a.limitDb,b.limitDb);
                for (int k=0;k<MaxFx;++k) {
                    auto& target=a.effect[k];
                    const auto& m=b.effect[k];
                    if (target.id!=m.id) target={m.id};
                    target.left=std::max(target.left,m.left);
                    target.right=std::max(target.right,m.right);
                    target.reductionDb=std::max(target.reductionDb,m.reductionDb);
                }
            }
            i=(i+1)%Capacity;
        }
        read.store(end,std::memory_order_release);
        return peaks;
    }

    // Audio thread only, caller supplies 2*frames floats.
    void render(float* out, int frames) noexcept {
        if (frames<=0) return;
        stream.accept([&](Stream* old, Stream& next) {
            pos = old ? (pos==old->plan.frames ? next.plan.frames : next.continueFrom(*old,pos)) : 0;
        });
        Stream* now=stream.live;
        const int target=seek.exchange(-1);
        if (target>=0 && now) {
            now->player.reset();
            pos=now->plan.clock.frame(target);
            age=rate;
        }
        cue.accept([&](Cue*,Cue&){age=0;});
        Meters levels;
        if (now && run.load()) {
            const bool looping=repeat.load();
            if (pos>=now->plan.frames) pos=0;
            now->render(pos,frames,out,looping);
            levels=now->player.meters();
            const auto future=int64_t(pos)+frames;
            if (!looping && future>=now->plan.frames) {
                pos=now->plan.frames;
                run.store(false);
            } else pos=int(future%now->plan.frames);
        } else std::fill_n(out,size_t(frames)*2,0.f);
        if (cue.live && age<rate/5) {
            cue.live->add(age,frames,out);
            age+=std::min(frames,rate/5-age);
            auto& master=levels.bus[Master];
            for (int i=0;i<frames;++i) {
                master.left=std::max(master.left,std::abs(out[i*2]));
                master.right=std::max(master.right,std::abs(out[i*2+1]));
            }
        }
        post(levels);
        head.store(now ? now->plan.clock.tick(pos) : 0);
    }
};
} // namespace ayaori::devices
