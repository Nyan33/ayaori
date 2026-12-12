// SPDX-License-Identifier: GPL-3.0-only
#include "dynamics.hpp"
#include <algorithm>
#include <cmath>

namespace ayaori::devices {
namespace {
float linear(int db10) noexcept { return std::pow(10.f, db10 / 200.f); }
}

void Trim::prepare(const Utility& u) noexcept {
    width = u.mono ? 0.f : u.width * .01f;
    const float gain = linear(u.gainDb10);
    left = gain * (1.f - std::max(0, u.balance) * .01f);
    right = gain * (1.f + std::min(0, u.balance) * .01f);
    flat = !u.enabled || (width == 1 && left == 1 && right == 1);
}

void Trim::process(float* data, int frames) const noexcept {
    if (flat) return;
    for (int i = 0; i < frames * 2; i += 2) {
        const float l = data[i], r = data[i+1];
        // M/S width leaves the mid untouched. Mono sums at -6 dB per side.
        const float delta = .5f * (width - 1) * (l - r);
        data[i] = left * (l + delta);
        data[i+1] = right * (r - delta);
    }
}
void Comp::prepare(const Compressor& c, int rate) noexcept {
    enabled = c.enabled;
    threshold = c.thresholdDb10 * .1;
    knee = c.kneeDb10 * .1;
    slope = 1 - 10. / c.ratio10;
    makeup = linear(c.makeupDb10);
    attack = -std::expm1(-10000. / (rate * c.attackMs10));
    release = -std::expm1(-1000. / (rate * c.releaseMs));
    reset();
}

double Comp::curveDb(double inputDb) const noexcept {
    const double over = inputDb - threshold;
    if (over <= -.5 * knee) return 0;
    if (over >= .5 * knee) return slope * over;
    // Quadratic knee with continuous value and slope at both joins.
    const double x = over + .5 * knee;
    return slope * x * x / (2 * knee);
}

float Comp::process(float* data, int frames) noexcept {
    if (!enabled) return 0;
    double peak = 0;
    for (int i = 0; i < frames * 2; i += 2) {
        const double input = std::max(std::abs(data[i]), std::abs(data[i+1]));
        const double target = input > 1e-8 ? curveDb(20 * std::log10(input)) : 0;
        reduction += (target - reduction) * (target > reduction ? attack : release);
        if (reduction < 1e-12) reduction = 0;
        peak = std::max(peak, reduction);
        const float gain = float(makeup * std::exp(-.11512925464970229 * reduction));
        data[i] *= gain;
        data[i+1] *= gain;
    }
    return float(peak);
}
void Guard::prepare(const Limiter& c, int rate) noexcept {
    enabled = c.enabled;
    input = linear(c.inputDb10);
    ceiling = linear(c.ceilingDb10);
    recovery = -std::expm1(-1000. / (rate * c.releaseMs));
    reset();
}

float Guard::process(float* data, int frames) noexcept {
    if (!enabled) return 0;
    double lowest = 1;
    for (int i = 0; i < frames * 2; i += 2) {
        const double left = std::isfinite(data[i]) ? double(data[i]) * input : 0.;
        const double right = std::isfinite(data[i+1]) ? double(data[i+1]) * input : 0.;
        const double peak = std::max(std::abs(left), std::abs(right));
        const double target = peak > ceiling ? ceiling / peak : 1.;
        gain = std::min(target, gain + recovery * (1.-gain));
        lowest = std::min(lowest, gain);
        data[i] = std::clamp(float(left * gain), -ceiling, ceiling);
        data[i+1] = std::clamp(float(right * gain), -ceiling, ceiling);
    }
    return lowest == 1 ? 0.f : float(-20. * std::log10(lowest));
}
} // namespace ayaori::devices
