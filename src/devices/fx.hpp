// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "delay.hpp"
#include "dynamics.hpp"
#include "equalizer.hpp"
#include "room.hpp"
#include "midi_out.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <string_view>
#include <string>
#include <stdexcept>
#include <variant>

namespace ayaori::devices {

constexpr int MaxFx = 16;
constexpr int MaxFxId = 1000000000;
// Integer project units round-trip the two pitch controls to one cent.
// Correction is a percentage; speed and note-to-note glide are milliseconds.
struct Neptunia {
    bool enabled{};
    int transposeCents{},formantCents{},correction=100,speedMs=35,glideMs=25;
    bool chromatic{}; // Auto correction switch (legacy wire name).
    int port=1;
    int tonic{},scale{}; // C..B, Chromatic / Major / Natural Minor / Harmonic Minor.
    std::string binarySha{}; // Empty selects built-in, otherwise exact approved external release.
    bool valid() const noexcept {
        return transposeCents>=-1200 && transposeCents<=1200 &&
               formantCents>=-1200 && formantCents<=1200 &&
               correction>=0 && correction<=100 && speedMs>=0 && speedMs<=500 &&
               glideMs>=0 && glideMs<=500 && port>=1 && port<=MaxMidiPort &&
               tonic>=0 && tonic<12 && scale>=0 && scale<4 &&
               (binarySha.empty() || (binarySha.size()==64 &&
                   std::all_of(binarySha.begin(),binarySha.end(),[](char c){
                        return (c>='0' && c<='9') || (c>='a' && c<='f');})));
    }
    bool operator==(const Neptunia&) const = default;
};
constexpr int neptuniaLatency(int rate) noexcept { return (rate*24+999)/1000; }

enum class Fx : int { Utility=1, Eq=2, Delay=3, Room=4, Dynamics=5, Limiter=6, Neptunia=7 };
using Parameters = std::variant<Utility,Equalizer,Delay,Reverb,Compressor,Limiter,Neptunia>;

struct FxInfo {
    Fx type;
    std::string_view key, name, category, detail;
    int latencyFrames;
    Parameters (*make)() noexcept;
};

// Latency is quoted at the reference rate of 48 kHz; runtime uses the actual rate. No
// discovery by file extension or manifest alone. An external host needs
// stereo FX I/O, verified state, delay compensation and an editor first.
template<class T>
constexpr FxInfo effect(Fx kind, std::string_view key, std::string_view name,
                        std::string_view category, std::string_view detail,int latency=0) {
    return {kind,key,name,category,detail,latency,[]() noexcept -> Parameters {
        T parameters{};
        parameters.enabled = true;
        return parameters;
    }};
}
inline constexpr std::array FxCatalog{
    effect<Utility>(Fx::Utility,"utility","Stereo utility","Tone","Trim, balance, width and mono"),
    effect<Equalizer>(Fx::Eq,"eq","Parametric EQ","Tone","Seven bands and a response graph"),
    effect<Delay>(Fx::Delay,"delay","Stereo delay","Space","Sync, feedback and ping-pong"),
    effect<Reverb>(Fx::Room,"room","Room reverb","Space","Room decay and damping"),
    effect<Compressor>(Fx::Dynamics,"comp","Compressor","Dynamics","Linked stereo compression"),
    effect<Limiter>(Fx::Limiter,"limiter","Peak limiter","Dynamics","Sample peak ceiling"),
    effect<Neptunia>(Fx::Neptunia,"neptunia","Neptunia","Pitch","MIDI pitch, correction and formant",neptuniaLatency(48000))
};
static_assert(FxCatalog.size()==std::variant_size_v<Parameters>);
inline const FxInfo* describeFx(Fx kind) noexcept {
    for (const auto& entry : FxCatalog) if (entry.type==kind) return &entry;
    return nullptr;
}
inline const FxInfo* describeFx(std::string_view key) noexcept {
    for (const auto& entry : FxCatalog) if (entry.key==key) return &entry;
    return nullptr;
}

struct Slot {
    int id{};           // Stable within one bus. Never the row number.
    int mix=100;        // 0 = unchanged input; 100 = exact processor output.
    Parameters settings{};
    Fx type() const noexcept { return FxCatalog[settings.index()].type; }
    bool enabled() const noexcept {
        return std::visit([](const auto& p){return p.enabled;},settings);
    }
    void power(bool state) noexcept {
        std::visit([state](auto& p){p.enabled=state;},settings);
    }
    bool valid() const noexcept {
        return id>0 && id<MaxFxId && mix>=0 && mix<=100 &&
               !settings.valueless_by_exception() &&
               std::visit([](const auto& p){return p.valid();},settings);
    }
    bool operator==(const Slot&) const = default;
};

// Physical capacity also fixes the worst-case number of operations in a
// render block. "entries" is deliberate: Qt reserves the identifier slots.
struct FxBus {
    std::array<Slot,MaxFx> entries{};
    int count{}, nextId=1;
    // Keep entries dense and ordered for audio. Only the mixer needs to
    // know where the visual gaps are. Zero is the original compact layout.
    int slotMask{};
    int positions() const noexcept { return slotMask ? slotMask : (1<<count)-1; }
    void positions(int bits) noexcept { slotMask=bits==((1<<count)-1)?0:bits; }
    int row(int index) const noexcept {
        if(index<0 || index>=count)return -1;
        auto bits=unsigned(positions());
        while(index-->0)bits&=bits-1;
        return std::countr_zero(bits);
    }
    int atRow(int position) const noexcept {
        if(position<0 || position>=MaxFx || !(positions() & (1<<position)))return -1;
        return std::popcount(unsigned(positions() & ((1<<position)-1)));
    }
    bool full() const noexcept { return count>=MaxFx || nextId>=MaxFxId; }
    bool valid() const noexcept {
        if (count<0 || count>MaxFx || nextId<1 || nextId>MaxFxId) return false;
        if (slotMask && (slotMask<0 || slotMask>=(1<<MaxFx) ||
                         slotMask==((1<<count)-1) || std::popcount(unsigned(slotMask))!=count))return false;
        for (int i=0;i<count;++i) {
            const auto& s=entries[i];
            if (!s.valid() || s.id>=nextId) return false;
            for (int j=0;j<i;++j) if (s.id==entries[j].id) return false;
        }
        for (int i=count;i<MaxFx;++i) if (entries[i]!=Slot{}) return false;
        return true;
    }
    int index(int id) const noexcept {
        for (int i=0;i<count;++i) if (entries[i].id==id) return i;
        return -1;
    }
    int first(Fx type) const noexcept {
        for (int i=0;i<count;++i) if (entries[i].type()==type) return entries[i].id;
        return 0;
    }
    Slot* find(int id) noexcept {
        const int i=index(id);
        return i<0 ? nullptr : &entries[i];
    }
    const Slot* find(int id) const noexcept {
        const int i=index(id);
        return i<0 ? nullptr : &entries[i];
    }
    template<class T> T& get(int id) {
        auto* s=find(id);
        if (!s) throw std::out_of_range("Unknown effect slot");
        return std::get<T>(s->settings);
    }
    template<class T> const T& get(int id) const {
        auto* s=find(id);
        if (!s) throw std::out_of_range("Unknown effect slot");
        return std::get<T>(s->settings);
    }
    // Return the new stable identity, or 0 without modifying the bus.
    int insert(int at, Parameters value, int mix=100) noexcept {
        Slot item{nextId,mix,std::move(value)};
        if (at<0 || at>count || full() || !item.valid()) return 0;
        const int occupied=positions();
        // Insert/duplicate next to the preceding insert. Shift only as far
        // as the nearest free space, even with row 16 already occupied.
        int gap=at?row(at-1)+1:0;
        while(gap<MaxFx && (occupied&(1<<gap)))++gap;
        if(gap==MaxFx)while(occupied&(1<<--gap)){}
        std::move_backward(entries.begin()+at,entries.begin()+count,entries.begin()+count+1);
        entries[at]=std::move(item); ++count;
        positions(occupied|(1<<gap));
        return nextId++;
    }
    int insert(int at, Fx type) noexcept {
        const auto* info=describeFx(type);
        return info ? insert(at,info->make()) : 0;
    }
    int insertAtRow(int position,Fx type) noexcept {
        if(position<0 || position>=MaxFx || atRow(position)>=0)return 0;
        const int occupied=positions();
        const int order=std::popcount(unsigned(occupied & ((1<<position)-1)));
        const int id=insert(order,type);
        if(id)positions(occupied|(1<<position));
        return id;
    }
    int append(Fx type) noexcept { return insert(count,type); }
    int append(Parameters settings) noexcept { return insert(count,std::move(settings)); }
    template<class T> T& add(T settings) {
        const int id=append(Parameters(std::move(settings)));
        if (!id) throw std::invalid_argument("No room or invalid effect");
        return get<T>(id);
    }
    template<class T> T& firstOf() {
        for (int i=0;i<count;++i)
            if (auto* p=std::get_if<T>(&entries[i].settings)) return *p;
        throw std::out_of_range("Effect not present");
    }
    template<class T> const T& firstOf() const {
        for (int i=0;i<count;++i)
            if (auto* p=std::get_if<T>(&entries[i].settings)) return *p;
        throw std::out_of_range("Effect not present");
    }
    int duplicate(int id) noexcept {
        const int i=index(id);
        if (i<0) return 0;
        return insert(i+1,entries[i].settings,entries[i].mix);
    }
    int replace(int id, Fx type) noexcept {
        auto* s=find(id);
        const auto* info=describeFx(type);
        if (!s || !info || nextId>=MaxFxId) return 0;
        *s={nextId,100,info->make()};
        return nextId++;
    }
    bool remove(int id,bool keepGap=false) noexcept {
        const int i=index(id);
        if (i<0) return false;
        const int remaining=positions() & ~(1<<row(i));
        std::move(entries.begin()+i+1,entries.begin()+count,entries.begin()+i);
        entries[--count]={};
        if(keepGap || slotMask)positions(remaining);
        return true;
    }
    bool move(int id, int destination) noexcept {
        const int from=index(id);
        if (from<0 || from==destination || destination<0 || destination>=count) return false;
        auto it=entries.begin();
        if (destination>from) std::rotate(it+from,it+from+1,it+destination+1);
        else std::rotate(it+destination,it+from,it+from+1);
        return true;
    }
    bool moveToRow(int id,int position) noexcept {
        const int from=index(id);
        if(from<0 || position<0 || position>=MaxFx)return false;
        const int to=atRow(position);
        if(to>=0)return move(id,to);
        const int occupied=positions() & ~(1<<row(from));
        const int order=std::popcount(unsigned(occupied & ((1<<position)-1)));
        if(order!=from && !move(id,order))return false;
        positions(occupied|(1<<position));
        return true;
    }
    bool operator==(const FxBus&) const = default;
};
} // namespace ayaori::devices
