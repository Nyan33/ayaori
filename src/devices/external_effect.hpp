// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "midi_out.hpp"
#include <cstdint>
#include <functional>
namespace ayaori::devices {
struct Slot;
// A control-side factory injected into a Plan by an authorizing host.
// Core does not interpret paths, discover modules or approve a processor.
class ExternalEffect {
public:
    virtual ~ExternalEffect()=default;
    virtual int latencyFrames() const noexcept=0;
    virtual void reset() noexcept=0;
    virtual void parameter(uint32_t id,float value) noexcept=0;
    virtual bool process(uint64_t position,int frames,const float*,float*,
                         std::span<const MidiEvent>,int first) noexcept=0;
};
using ExternalEffectFactory=std::function<std::unique_ptr<ExternalEffect>(int bus,const Slot&,int rate)>;
}
