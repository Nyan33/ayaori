// SPDX-License-Identifier: GPL-3.0-only
#include "sampler.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ayaori::devices {
namespace {
int timecents(int tc, int rate, int scale = 0) noexcept {
    if (tc == -32768) return 0;
    return int(std::lround(rate * std::exp2(std::clamp(tc + scale, -12000, 8000) / 1200.)));
}
}

void Sampler::prepare(const Plan& plan, int track) {
    lanes.clear();
    const auto& instrument = plan.rack.instruments[track];
    font = instrument.font;
    if (!instrument.enabled || instrument.kinu) return;
    const auto& patch = *font->find(instrument.bank, instrument.program);
    std::vector<Tone> notes;
    for (const auto& n : plan.tones)
        if (n.track == track && n.level > 0) notes.push_back(n);
    std::stable_sort(notes.begin(), notes.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    for (const auto& n : notes) {
        int layers = 0;
        for (const auto& z : patch.zones) {
            if (!z.matches(n.pitch, n.velocity)) continue;
            if (++layers > LayerLimit) break;
            if (z.exclusive) {
                for (auto& lane : lanes) {
                    auto& other = lane.back();
                    if (other.zone->exclusive == z.exclusive && other.first < n.first)
                        other.end = std::min(n.first, other.end);
                }
            }
            const int key = z.keyOverride == -1 ? n.pitch : z.keyOverride;
            const int velocity = z.velOverride == -1 ? n.velocity : z.velOverride;
            const double level = n.level * velocity / n.velocity *
                                 std::pow(10., (instrument.levelDb10 - z.attenuation) / 200.);
            const double pan = (z.pan + 500) * std::numbers::pi / 2000.;
            const double ratio = std::exp2(((key - z.root) * z.scale + z.tune) / 1200.);
            const int release = timecents(z.release, plan.rate);
            Voice v{&z, n.first, n.end, n.end + release,
                    z.rate * ratio / plan.rate, level * std::cos(pan), level * std::sin(pan),
                    timecents(z.delay, plan.rate), timecents(z.attack, plan.rate),
                    timecents(z.hold, plan.rate, z.keyHold * (60 - key)),
                    timecents(z.decay, plan.rate, z.keyDecay * (60 - key)), release,
                    -z.sustain * std::log(10.) / 200., 0, n.glide};
            if (n.glide) v.atDelay = n.glide->at(v.delay);
            v.atOff = v.envelope(n.end - n.first);
            auto it = std::find_if(lanes.begin(), lanes.end(), [&](const auto& lane) {
                return lane.back().end <= v.first;
            });
            if (it != lanes.end()) it->push_back(v);
            else if (lanes.size() < Polyphony) lanes.push_back({v});
            else {
                // Voice stealing: prefer a releasing layer, then the earliest
                // key-up. No allocation, sorting or stealing in the callback.
                auto& lane = *std::min_element(lanes.begin(), lanes.end(), [](auto& a, auto& b) {
                    return a.back().off < b.back().off;
                });
                lane.back().end = v.first;
                lane.push_back(v);
            }
        }
    }
}

double Sampler::Voice::envelope(int age) const noexcept {
    age -= delay;
    if (age < 0) return 0;
    if (age < attack) return age / double(attack);
    age -= attack + hold;
    if (age <= 0 || !sustain) return 1;
    return std::exp(age < decay ? sustain * age / decay : sustain);
}

double Sampler::Voice::cursor(int age, double phase) const noexcept {
    const auto& z = *zone;
    auto wrap = [&](double x) {
        return x < z.loopEnd ? x : z.loopFirst + std::fmod(x - z.loopFirst, z.loopEnd - z.loopFirst);
    };
    const int gate = off - first;
    const double elapsed = phase - (glide ? atDelay : delay);
    if (z.loopMode == 3 && age >= gate) {
        const double released = glide ? glide->at(gate)-atDelay : double(gate-delay);
        return wrap(z.first + step * released) + step * (elapsed-released);
    }
    const double offset = z.first + step * elapsed;
    return z.loopMode & 1 ? wrap(offset) : offset;
}

void Sampler::Voice::mix(const SoundFont& font, const GainMap& gains, int pos, int count,
                         float* stereo) const noexcept {
    const int start = std::max(first + delay, pos), last = std::min(end, pos + count);
    if (start >= last || first + delay >= off) return;
    const GainTick* segment = nullptr;
    if (!gains.empty()) {
        auto after = std::upper_bound(gains.begin(), gains.end(), start,
            [](int i, const auto& g) { return i < g.first; });
        segment = &*(after - 1);
    }
    for (int i = start; i < last; ++i) {
        const int age = i - first;
        double l = left, r = right, phase = age;
        if (glide) {
            const auto pos = glide->position(age);
            phase = pos.phase;
            pos.expression.apply(l,r);
        }
        const double at = cursor(age,phase);
        if (at >= zone->end) break;
        const int a = int(at);
        const bool looping = zone->loopMode == 1 || (zone->loopMode == 3 && i < off);
        const int b = looping && a + 1 == zone->loopEnd
            ? zone->loopFirst : std::min(a + 1, zone->end - 1);
        // Release from the value at key-up, even during attack.
        double gain = i < off ? envelope(age) : atOff * std::exp(-11.513 * (i - off) / release);
        if (segment) {
            if (i >= segment[1].first) ++segment;
            gain *= segment->gain + (i - segment->first) * segment->slope;
        }
        const double value = gain * std::lerp(double(font.sample(a)), double(font.sample(b)), at - a);
        stereo[2*(i-pos)] += float(value * l);
        stereo[2*(i-pos)+1] += float(value * r);
    }
}

void Sampler::render(const GainMap& gains, int first, int frames, float* stereo) const noexcept {
    std::fill_n(stereo, size_t(frames) * 2, 0.f);
    for (const auto& lane : lanes) {
        auto it = std::lower_bound(lane.begin(), lane.end(), first,
            [](const Voice& v, int f) { return v.end <= f; });
        while (it != lane.end() && it->first < first + frames)
            (it++)->mix(*font, gains, first, frames, stereo);
    }
}
} // namespace ayaori::devices
