// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../../automation.hpp"
#include <vector>

namespace ayaori::devices {

struct Delay {
    bool enabled{}, sync = true, pingPong{};
    int ms = 375, ticks = 720; // Free time and dotted 1/8 remembered separately.
    // Fresh inserts leave headroom even when stacked. Explicitly stored
    // levels and independently adjustable returns can still exceed unity.
    int dry = 86, wet = 10, feedback = 28;
    bool valid() const noexcept {
        return ms >= 1 && ms <= 2000 && ticks >= 80 && ticks <= 3840 &&
            dry >= 0 && dry <= 100 && wet >= 0 && wet <= 100 &&
            feedback >= 0 && feedback <= 95;
    }
    bool operator==(const Delay&) const = default;
};

class Echo {
public:
    void prepare(const Delay&, int rate);
    void reserveTaps(int ticks,int ms,int rate);
    void retune(const Delay& d) noexcept {settings=d;}
    void reset() noexcept { cursor = valid = 0; }
    bool active() const noexcept { return settings.enabled; }
    // Transfer the line, not the controls, on a live revision. Different
    // tap lengths start from silence instead of reading incompatible data.
    void continueFrom(Echo& old) noexcept {
        if (!active() || !old.active() || old.line.size() != line.size()) return;
        line.swap(old.line);
        cursor = old.cursor;
        valid = old.valid;
    }
    void process(const ClockMap&, int first, int frames, float* stereo) noexcept;
private:
    struct Pair { float l{}, r{}; };
    Pair tap(double distance) const noexcept;
    std::vector<Pair> line;
    int cursor{}, valid{};
    Delay settings;
};
} // namespace ayaori::devices
