// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "soundfont.hpp"
#include "equalizer.hpp"
#include "delay.hpp"
#include "dynamics.hpp"
#include "room.hpp"
#include <array>

namespace ayaori::devices {

constexpr int Master = 3;

struct Instrument {
    // When disabled, the original track generator remains the source.
    bool enabled{};
    SoundFont::Ptr font;
    int bank{}, program{}, levelDb10 = -60;
    bool valid() const noexcept {
        return levelDb10 >= -600 && levelDb10 <= 60 &&
            (font ? font->find(bank, program) != nullptr
                  : !enabled && !bank && !program);
    }
    bool operator==(const Instrument& b) const noexcept {
        return enabled == b.enabled && bank == b.bank && program == b.program &&
            levelDb10 == b.levelDb10 && (font == b.font ||
            (font && b.font && font->digest() == b.font->digest()));
    }
};

struct Bus {
    Utility utility;
    Equalizer equalizer;
    Delay delay;
    Reverb reverb;
    Compressor compressor;
    bool valid() const noexcept {
        return utility.valid() && equalizer.valid() && delay.valid() &&
               reverb.valid() && compressor.valid();
    }
    bool operator==(const Bus&) const = default;
};

struct State {
    std::array<Instrument, Master> instruments{};
    std::array<Bus, Master + 1> bus{};
    Limiter limiter;
    bool valid() const noexcept {
        if (!limiter.valid()) return false;
        for (auto& b : bus) if (!b.valid()) return false;
        for (auto& i : instruments) if (!i.valid()) return false;
        return true;
    }
    bool operator==(const State&) const = default;
};
} // namespace ayaori::devices
