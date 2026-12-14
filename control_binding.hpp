// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "src/devices/routing.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace ayaori {
// Stable wire values. Owner and device identity are separate from the
// playlist row; Master can never alias the sixteenth instrument track.
enum class OwnerKind : int { None=0, Track=1, Master=2, Group=3 };
enum class DeviceKind : int {
    Strip=1, Insert=2, AyInstrument=3, VstInstrument=4, VstInsert=5,
    SoundFont=6, Legacy=7
};
// Ordinary drawing extends the preceding envelope; capture is an
// intentional user gesture and starts at the value just touched.
enum class ControlSeed { Held, Touched };
struct ControlKey {
    OwnerKind kind{};
    int owner{}; // track or submix 1-based id; Master alone has id 0
    DeviceKind device{};
    int instance{}; // FxBus slot, not the order of slots
    int type{};     // insert processor type; must match instance
    uint32_t parameter{}; // vendor ids include zero
    int orphan{}; // first detached clip id, never a new live instance
    constexpr bool operator==(const ControlKey&) const=default;
    constexpr int bus() const noexcept {
        if(kind==OwnerKind::Track && owner>0 && owner<=MaxTracks)return owner-1;
        if(kind==OwnerKind::Master && !owner)return devices::Master;
        if(kind==OwnerKind::Group && owner>0 && owner<=devices::MaxBuses)
            return devices::FirstBus+(owner-1);
        return -1;
    }
    constexpr bool external() const noexcept {
        return device==DeviceKind::AyInstrument || device==DeviceKind::VstInstrument ||
               device==DeviceKind::VstInsert;
    }
    static constexpr ControlKey make(int bus,DeviceKind device,uint32_t parameter,int id=0,int type=0) noexcept {
        if(bus<0 || bus>=devices::BusCount)return {};
        if(bus<devices::Master)return {OwnerKind::Track,bus+1,device,id,type,parameter};
        if(bus==devices::Master)return {OwnerKind::Master,0,device,id,type,parameter};
        return {OwnerKind::Group,bus-devices::FirstBus+1,device,id,type,parameter};
    }
};
// Nine decimal places give finer resolution than the float plug-in ABI.
// Keep keys non-negative and their difference representable even on MSVC.
inline constexpr int ControlScale=1'000'000'000;
struct ControlInfo {
    std::string name,unit,identity;
    double minimum{},maximum{},initial{};
    int steps{}; // Number of intervals, not positions. 0 = continuous.
    std::string source{}; // Human-readable source survives removal; never a file path.
    bool operator==(const ControlInfo&) const=default;
    double normalized(double value) const noexcept {
        if(!std::isfinite(value) || !(maximum>minimum))return 0.;
        auto fraction=std::clamp((value-minimum)/(maximum-minimum),0.,1.);
        return steps>0?std::round(fraction*steps)/steps:fraction;
    }
    int encode(double value) const noexcept {
        return int(std::lround(normalized(value)*ControlScale));
    }
    double native(double code) const noexcept {
        auto fraction=std::clamp(code/ControlScale,0.,1.);
        if(steps>0)fraction=std::round(fraction*steps)/steps;
        return std::lerp(minimum,maximum,fraction);
    }
    bool valid() const noexcept;
};
}
