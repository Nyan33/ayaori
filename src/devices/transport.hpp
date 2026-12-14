// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "meter_queue.hpp"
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
    MeterQueue levelsForUi;
public:
    explicit Transport(int sampleRate = Rate) : rate(sampleRate), age(rate) {}
    void publish(const Song& song, int minimumTicks = 0) {
        stream.publish(std::make_unique<Stream>(song,rate,minimumTicks));
    }
    void hit(const Song& song, int bus, int key, int velocity) {
        cue.publish(std::make_unique<Cue>(song,bus,key,velocity,rate));
    }
    void collect() { stream.collect(); cue.collect(); }
    void play() noexcept { run.store(true); }
    void pause() noexcept { run.store(false); } // Keep playhead and effect memories.
    void setLoop(bool value) noexcept { repeat.store(value); }
    bool loops() const noexcept { return repeat.load(); }
    void stop() noexcept { run.store(false); seek.store(0); }
    void jump(int tick) noexcept { seek.store(std::clamp(tick,0,MaxSongTicks-1)); }
    bool playing() const noexcept { return run.load(); }
    int tick() const noexcept { return head.load(); }
    Meters meters() noexcept { return levelsForUi.meters(); }

    // Audio thread only, caller supplies 2*frames floats.
    void render(float* out, int frames) noexcept {
        if (frames<=0) return;
        const bool looping=repeat.load();
        stream.accept([&](Stream* old, Stream& next) {
            if (!old) pos=0;
            else if (!looping && pos==old->plan.frames) pos=next.plan.frames;
            else pos=next.continueFrom(*old,pos);
        });
        Stream* now=stream.live;
        const int target=seek.exchange(-1);
        if (target>=0 && now) {
            now->player.reset();
            pos=now->plan.clock.frame(std::min(target,now->plan.clock.endTick-1));
            age=rate;
        }
        cue.accept([&](Cue*,Cue&){age=0;});
        Meters levels;
        if (now && run.load()) {
            const auto range=now->plan.range(looping);
            if (pos<range.first || pos>=range.end) pos=range.first;
            const int cold=now->player.prime(now->plan,pos,frames,looping);
            if(cold)std::fill_n(out,2*cold,0.f);
            if(cold<frames) {
                now->render(pos,frames-cold,out+2*cold,looping);
                levels=now->player.meters();
            }
            const auto future=int64_t(pos)+frames-cold;
            if (!looping && future>=now->plan.frames) {
                pos=now->plan.frames;
                run.store(false);
            } else pos=range.wrap(future);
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
        levelsForUi.post(levels);
        head.store(now ? now->plan.clock.tick(pos) : 0);
    }
};
} // namespace ayaori::devices
