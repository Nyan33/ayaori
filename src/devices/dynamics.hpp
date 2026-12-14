// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace ayaori::devices {

struct Utility {
    bool enabled{}, mono{};
    int gainDb10{}, balance{}, width = 100;
    bool valid() const noexcept {
        return gainDb10 >= -600 && gainDb10 <= 120 && balance >= -100 &&
               balance <= 100 && width >= 0 && width <= 200;
    }
    bool operator==(const Utility&) const = default;
};

class Trim {
public:
    void prepare(const Utility&) noexcept;
    void process(float* stereo, int frames) const noexcept;
    bool active() const noexcept { return !flat; }
private:
    bool flat = true;
    float left = 1, right = 1, width = 1;
};

struct Compressor {
    bool enabled{};
    int thresholdDb10 = -180, ratio10 = 30;
    int attackMs10 = 100, releaseMs = 120, kneeDb10 = 60, makeupDb10{};
    bool valid() const noexcept {
        return thresholdDb10 >= -600 && thresholdDb10 <= 0 && ratio10 >= 10 && ratio10 <= 200 &&
               attackMs10 >= 1 && attackMs10 <= 2000 && releaseMs >= 5 && releaseMs <= 2000 &&
               kneeDb10 >= 0 && kneeDb10 <= 240 && makeupDb10 >= -120 && makeupDb10 <= 180;
    }
    bool operator==(const Compressor&) const = default;
};

class Comp {
public:
    void prepare(const Compressor&, int sampleRate) noexcept;
    void retune(const Compressor& c,int rate) noexcept {
        const auto memory=reduction;prepare(c,rate);reduction=memory;
    }
    void reset() noexcept { reduction = 0; }
    void continueFrom(const Comp& old) noexcept {
        if (enabled && old.enabled) reduction = old.reduction;
    }
    bool active() const noexcept { return enabled; }
    // Returns the block maximum gain reduction, in dB, before makeup.
    float process(float* stereo, int frames) noexcept;
    double curveDb(double inputDb) const noexcept;
private:
    bool enabled{};
    double threshold{}, slope{}, knee{}, makeup{}, attack{}, release{}, reduction{};
};

struct Limiter {
    bool enabled{};
    int inputDb10{}, ceilingDb10 = -10, releaseMs = 100;
    bool valid() const noexcept {
        return inputDb10 >= -180 && inputDb10 <= 180 && ceilingDb10 >= -240 &&
               ceilingDb10 <= 0 && releaseMs >= 5 && releaseMs <= 2000;
    }
    bool operator==(const Limiter&) const = default;
};

// Linked, zero-lookahead sample peak guard. Not a true-peak limiter:
// no prediction of intersample peaks, no hidden latency compensation.
class Guard {
public:
    void prepare(const Limiter&, int sampleRate) noexcept;
    void retune(const Limiter& c,int rate) noexcept {
        const auto memory=gain;prepare(c,rate);gain=memory;
    }
    void reset() noexcept { gain = 1; }
    void continueFrom(const Guard& old) noexcept {
        if (enabled && old.enabled) gain = old.gain;
    }
    float process(float* stereo, int frames) noexcept;
private:
    bool enabled{};
    double gain = 1, recovery{};
    float input = 1, ceiling = 1;
};

} // namespace ayaori::devices
