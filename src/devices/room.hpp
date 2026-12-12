// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <vector>

namespace ayaori::devices {
struct Reverb {
    bool enabled{};
    int preMs = 12, decayMs = 1350, damping = 58, mix = 16;
    bool valid() const noexcept {
        return preMs >= 0 && preMs <= 150 && decayMs >= 150 && decayMs <= 8000 &&
               damping >= 0 && damping <= 100 && mix >= 0 && mix <= 100;
    }
    bool operator==(const Reverb&) const = default;
};

// Eight delay lines, orthogonal scattering and per-line RT60 feedback.
// Prepared storage is reused even when the host seeks or loops.
class Room {
public:
    void prepare(const Reverb&, int rate);
    void reset() noexcept;
    bool active() const noexcept { return wet > 0; }
    void continueFrom(Room& old) noexcept;
    void process(float* stereo, int frames) noexcept;
private:
    struct Line {
        std::vector<float> data;
        int cursor{}, valid{};
        float filter{}, decay{};
        void reset() noexcept { cursor = valid = 0; filter = 0; }
        float read() const noexcept { return valid == int(data.size()) ? data[cursor] : 0; }
        void write(float value) noexcept;
    };
    std::array<Line,8> lines;
    std::array<Line,2> pre;
    float wet{}, damp{};
};
} // namespace ayaori::devices
