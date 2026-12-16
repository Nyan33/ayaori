// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "soundfont.hpp"
#include "fx.hpp"
#include "routing.hpp"
#include "kinu.hpp"
#include <algorithm>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace ayaori::devices {

struct Instrument {
    // When disabled, the original track generator remains the source.
    bool enabled{};
    SoundFont::Ptr font;
    int bank{}, program{}, levelDb10 = -60;
    std::optional<KinuPatch> kinu;
    // Port zero is reserved for ordinary audio instruments. A disabled
    // MIDI sender retains its route and stays silent, never a fallback synth.
    int midiPort{};
    static Instrument midiOut(int port=1) {
        if(port<1 || port>MaxMidiPort)throw std::invalid_argument("Invalid MIDI Out port");
        Instrument out;
        out.enabled=true;
        out.midiPort=port;
        return out;
    }
    bool valid() const noexcept {
        if(midiPort)return midiPort>=1 && midiPort<=MaxMidiPort &&
            !font && !kinu && !bank && !program && levelDb10==-60;
        return levelDb10 >= -600 && levelDb10 <= 60 &&
            (kinu ? (!font && !bank && !program && kinu->valid())
                  : font ? font->find(bank, program) != nullptr
                  : !enabled && !bank && !program);
    }
    bool operator==(const Instrument& b) const noexcept {
        return midiPort == b.midiPort && kinu == b.kinu && enabled == b.enabled && bank == b.bank && program == b.program &&
            levelDb10 == b.levelDb10 && (font == b.font ||
            (font && b.font && font->missing()==b.font->missing() && font->digest() == b.font->digest()));
    }
};

// Song is a value (undo snapshots, worker jobs, UI drafts). A full rack
// inline in every draft would exhaust a 1 MiB stack. Keep the fixed extent
// and independent deep copies, but allocate on construction, off the audio
// thread. There is deliberately no resize/clear, including on bus = {}.
template<class T, std::size_t N>
class RackRows {
    std::vector<T> rows = std::vector<T>(N);
public:
    // UI controls may hold a bus reference across an undo or project swap.
    // Move the elements, never steal the source or replace the destination
    // storage. Both value objects keep their fixed row addresses throughout.
    RackRows() = default;
    RackRows(const RackRows&) = default;
    RackRows(RackRows&& other) : RackRows() { *this=std::move(other); }
    RackRows& operator=(const RackRows& other) {
        if(this!=&other) std::copy(other.begin(),other.end(),begin());
        return *this;
    }
    RackRows& operator=(RackRows&& other) noexcept(std::is_nothrow_move_assignable_v<T>) {
        if(this!=&other) std::move(other.begin(),other.end(),begin());
        return *this;
    }
    T& operator[](std::size_t i) noexcept { return rows[i]; }
    const T& operator[](std::size_t i) const noexcept { return rows[i]; }
    auto size() const noexcept { return rows.size(); }
    auto begin() noexcept { return rows.begin(); }
    auto end() noexcept { return rows.end(); }
    auto begin() const noexcept { return rows.begin(); }
    auto end() const noexcept { return rows.end(); }
    bool operator==(const RackRows&) const = default;
};

struct State {
    RackRows<Instrument, Master> instruments;
    RackRows<FxBus, BusCount> bus;
    Routing routing;
    bool hasRouting() const noexcept {return routing!=Routing{};}
    bool removeBus(int id) {
        if(id<FirstBus || !routing.exists(id))return false;
        routing.remove(id);
        bus[id]={};
        return true;
    }
    bool valid() const noexcept {
        if (instruments.size()!=Master || bus.size()!=BusCount || !routing.valid()) return false;
        for(int i=FirstBus;i<BusCount;++i)if(!routing.exists(i) && bus[i]!=FxBus{})return false;
        for (auto& b : bus) if (!b.valid()) return false;
        for (auto& i : instruments) if (!i.valid()) return false;
        return true;
    }
    bool hasMidiRouting() const noexcept {
        for(const auto& item:instruments)if(item.midiPort)return true;
        for(const auto& chain:bus)if(chain.first(Fx::Neptunia))return true;
        return false;
    }
    // Retain a selected key even while Auto is off or the insert is bypassed.
    bool hasVoiceKey() const noexcept {
        for(const auto& chain:bus)
            for(const auto& slot:chain.entries)
                if(const auto* p=std::get_if<Neptunia>(&slot.settings);p && (p->tonic || p->scale))
                    return true;
        return false;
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
