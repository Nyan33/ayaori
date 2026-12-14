// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "player.hpp"
#include <algorithm>
#include <atomic>
#include <memory>

namespace ayaori::devices {

class MeterQueue {
    static_assert(std::atomic<int>::is_always_lock_free);
    // Bounded SPSC: skip a meter update when the display is stalled. Never
    // stall the renderer. The UI drains all pending peaks in one refresh.
    static constexpr int Capacity = 128;
    // 17 full mixer buses per packet; reserve once, not on a UI stack
    // or in the audio callback.
    std::unique_ptr<Meters[]> queue=std::make_unique<Meters[]>(Capacity);
    std::atomic<int> write{},read{};
public:
    void post(const Meters& value) noexcept {
        int i = write.load(std::memory_order_relaxed);
        int next = (i+1)%Capacity;
        if (next == read.load(std::memory_order_acquire)) return;
        queue[i] = value;
        write.store(next,std::memory_order_release);
    }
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
                    target.voice=m.voice; // pitch is a position, not a peak
                }
            }
            i=(i+1)%Capacity;
        }
        read.store(end,std::memory_order_release);
        return peaks;
    }
};
} // namespace ayaori::devices
