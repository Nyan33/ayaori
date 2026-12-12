// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "soundfont.hpp"
#include "fx.hpp"
#include "kinu.hpp"
#include <optional>
#include <array>

namespace ayaori::devices {

constexpr int Master = 3;

struct Instrument {
    // When disabled, the original track generator remains the source.
    bool enabled{};
    SoundFont::Ptr font;
    int bank{}, program{}, levelDb10 = -60;
    std::optional<KinuPatch> kinu;
    bool valid() const noexcept {
        return levelDb10 >= -600 && levelDb10 <= 60 &&
            (kinu ? (!font && !bank && !program && kinu->valid())
                  : font ? font->find(bank, program) != nullptr
                  : !enabled && !bank && !program);
    }
    bool operator==(const Instrument& b) const noexcept {
        return kinu == b.kinu && enabled == b.enabled && bank == b.bank && program == b.program &&
            levelDb10 == b.levelDb10 && (font == b.font ||
            (font && b.font && font->digest() == b.font->digest()));
    }
};

struct State {
    std::array<Instrument, Master> instruments{};
    std::array<FxBus, Master + 1> bus{};
    bool valid() const noexcept {
        for (auto& b : bus) if (!b.valid()) return false;
        for (auto& i : instruments) if (!i.valid()) return false;
        return true;
    }
    bool hasExtendedKinu() const noexcept {
        for(const auto& item:instruments)if(item.kinu&&item.kinu->expanded())return true;
        return false;
    }
    bool hasKinu() const noexcept {
        for(const auto& item:instruments)if(item.kinu)return true;
        return false;
    }
    bool operator==(const State&) const = default;
};
} // namespace ayaori::devices
