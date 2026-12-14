// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>

namespace ayaori::devices {

enum class Filter : int { Off, Bell, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass };

struct Band {
    Filter type;
    int hz, gainDb10 = 0, q100 = 71;
    bool valid() const noexcept {
        return type >= Filter::Off && type <= Filter::BandPass &&
            hz >= 20 && hz <= 20000 && gainDb10 >= -180 && gainDb10 <= 180 &&
            q100 >= 10 && q100 <= 1200;
    }
    bool hasGain() const noexcept {
        return type == Filter::Bell || type == Filter::LowShelf || type == Filter::HighShelf;
    }
    bool operator==(const Band&) const = default;
};

struct Equalizer {
    bool enabled{};
    std::array<Band, 7> bands{{
        {Filter::LowShelf, 75}, {Filter::Bell, 180}, {Filter::Bell, 420},
        {Filter::Bell, 1000}, {Filter::Bell, 2400}, {Filter::Bell, 5800},
        {Filter::HighShelf, 12800}
    }};
    bool valid() const noexcept {
        for (auto& b : bands) if (!b.valid()) return false;
        return true;
    }
    bool operator==(const Equalizer&) const = default;
};

// Control thread computes coefficients once. Plotting evaluates these exact
// transfer functions; no FFT, smoothing or changes to playback state.
class Eq {
public:
    void prepare(const Equalizer&, int sampleRate) noexcept;
    void retune(const Equalizer&) noexcept;
    void reset() noexcept;
    void continueFrom(const Eq& old) noexcept {
        for (std::size_t i=0; i<sections.size(); ++i) {
            auto& now = sections[i];
            const auto& prior = old.sections[i];
            if (!now.bypass && !prior.bypass && now.a1 == prior.a1 && now.a2 == prior.a2 &&
                now.b0 == prior.b0 && now.b1 == prior.b1 && now.b2 == prior.b2)
                now.memory = prior.memory;
        }
    }
    double responseDb(double hz, int band = -1) const noexcept;
    void process(float* stereo, int frames) noexcept;
    bool active() const noexcept { return !flat; }
private:
    struct Section {
        double b0 = 1, b1{}, b2{}, a1{}, a2{};
        bool bypass = true;
        struct Memory { double z1{}, z2{}; };
        std::array<Memory, 2> memory{};
    };
    static Section design(const Band&, int sampleRate) noexcept;
    std::array<Section, 7> sections{};
    int rate = 48000;
    bool flat = true;
};
} // namespace ayaori::devices
