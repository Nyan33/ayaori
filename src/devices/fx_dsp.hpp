// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "fx.hpp"

namespace ayaori::devices {

constexpr int Block = 256;
struct SlotMeter {
    int id{};
    float left{},right{},reductionDb{};
};
struct BusMeter {
    float left{},right{},reductionDb{},limitDb{};
    std::array<SlotMeter,MaxFx> effect{};
    const SlotMeter* find(int id) const noexcept {
        if (id) for (const auto& m : effect) if (m.id==id) return &m;
        return nullptr;
    }
};

// One runtime per physical slot. Control-thread preparation only; sample
// memory belongs to unique Echo/Room instances. No shared scratch across
// streams or channels. Processing always divides requests into fixed blocks.
class FxChain {
public:
    void prepare(const FxBus&, int rate);
    void reset() noexcept;
    void continueFrom(FxChain& old) noexcept;
    void process(const ClockMap&, int first, int frames, float* stereo, BusMeter&) noexcept;
    bool audible() const noexcept { return hasMix; }
private:
    struct Unit {
        int id{};
        Fx type{};
        int mix{};
        bool enabled{};
        std::variant<Trim,Eq,Echo,Room,Comp,Guard> dsp;
        void prepare(const Slot&,int rate);
        void reset() noexcept;
        void continueFrom(Unit& old) noexcept;
        float apply(const ClockMap&, int first, int frames, float*) noexcept;
    };
    std::vector<Unit> units;
    std::array<float,2*Block> dry{};
    bool hasMix{};
    int hz{};
};
} // namespace ayaori::devices
