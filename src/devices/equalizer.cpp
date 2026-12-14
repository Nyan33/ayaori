// SPDX-License-Identifier: GPL-3.0-only
#include "equalizer.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace ayaori::devices {
namespace {
constexpr double tau = 2 * std::numbers::pi;
}

// Normalized biquad transfer functions: https://www.w3.org/TR/audio-eq-cookbook/
// Shelves use Q like the bells, not a rescaled bandwidth or slope control.
Eq::Section Eq::design(const Band& band, int rate) noexcept {
    if (!band.valid() || band.type == Filter::Off || (band.hasGain() && !band.gainDb10))
        return {};
    const double w = tau * std::min(double(band.hz) / rate, .475);
    const double c = std::cos(w);
    const double a = std::sin(w) * 50 / band.q100;
    const double g = std::pow(10., band.gainDb10 / 400.);
    auto normalized = [](double b0, double b1, double b2, double a0, double a1, double a2) {
        return Section{b0/a0, b1/a0, b2/a0, a1/a0, a2/a0, false};
    };
    switch (band.type) {
    case Filter::Bell:
        return normalized(1+a*g, -2*c, 1-a*g, 1+a/g, -2*c, 1-a/g);
    case Filter::LowCut:
        return normalized((1+c)/2, -1-c, (1+c)/2, 1+a, -2*c, 1-a);
    case Filter::HighCut:
        return normalized((1-c)/2, 1-c, (1-c)/2, 1+a, -2*c, 1-a);
    case Filter::Notch:
        return normalized(1, -2*c, 1, 1+a, -2*c, 1-a);
    case Filter::BandPass:
        return normalized(a, 0, -a, 1+a, -2*c, 1-a);
    case Filter::LowShelf:
    case Filter::HighShelf: {
        const double s = band.type == Filter::LowShelf ? 1 : -1;
        const double h = g + 1, l = g - 1, d = 2 * std::sqrt(g) * a;
        return normalized(g*(h-s*l*c+d), 2*g*(s*l-h*c), g*(h-s*l*c-d),
                          h+s*l*c+d, -2*(s*l+h*c), h+s*l*c-d);
    }
    default:
        return {};
    }
}

void Eq::prepare(const Equalizer& eq, int sampleRate) noexcept {
    rate = sampleRate;
    flat = true;
    for (size_t i = 0; i < sections.size(); ++i) {
        sections[i] = eq.enabled ? design(eq.bands[i], rate) : Section{};
        flat &= sections[i].bypass;
    }
}

void Eq::retune(const Equalizer& eq) noexcept {
    // Preserve filter memory through coefficient changes. Muted bands do
    // not inherit stale history if they are switched back in.
    const auto previous=sections;
    prepare(eq,rate);
    for(size_t i=0;i<sections.size();++i)
        if(!sections[i].bypass && !previous[i].bypass)sections[i].memory=previous[i].memory;
}

void Eq::reset() noexcept {
    for (auto& b : sections) b.memory = {};
}

double Eq::responseDb(double hz, int band) const noexcept {
    const auto z = std::polar(1., -tau * std::clamp(hz / rate, 0., .5));
    double power = 1;
    for (int i = 0; i < int(sections.size()); ++i) {
        const auto& b = sections[i];
        if (b.bypass || (band != -1 && band != i)) continue;
        const auto num = b.b0 + z * (b.b1 + z * b.b2);
        const auto den = 1. + z * (b.a1 + z * b.a2);
        power *= std::norm(num) / std::norm(den);
    }
    return 10 * std::log10(std::max(1e-12, power));
}

void Eq::process(float* stereo, int frames) noexcept {
    if (flat) return;
    for (auto& b : sections) {
        if (b.bypass) continue;
        for (int i = 0; i < frames * 2; ++i) {
            auto& m = b.memory[i & 1];
            const double x = stereo[i];
            const double y = b.b0*x + m.z1;
            m.z1 = b.b1*x - b.a1*y + m.z2;
            m.z2 = b.b2*x - b.a2*y;
            if (std::abs(m.z1) < 1e-24 && std::abs(m.z2) < 1e-24) m = {};
            stereo[i] = float(y);
        }
    }
}
} // namespace ayaori::devices
