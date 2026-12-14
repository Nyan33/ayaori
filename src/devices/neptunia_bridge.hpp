// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "fx.hpp"
#include "dsp/neptunia.hpp"
#include <cmath>

namespace ayaori::devices {
// One conversion boundary between the author's continuous controls, the
// integer project codec and the very same DSP that ships in the SDK effect.
inline ::neptunia::Parameters voiceParameters(const Neptunia& p) noexcept {
    return {p.transposeCents/100.f,p.formantCents/100.f,p.correction/100.f,
            float(p.speedMs),float(p.glideMs),p.chromatic,p.tonic,p.scale};
}
inline Neptunia voiceState(const ::neptunia::Parameters& value,int port,bool enabled) noexcept {
    auto round=[](float v,int lo,int hi){
        return std::isfinite(v) ? int(std::lround(std::clamp(v,float(lo),float(hi)))) : lo;
    };
    return {enabled,round(value.transposeSemitones*100,-1200,1200),
            round(value.formantSemitones*100,-1200,1200),round(value.correction*100,0,100),
            round(value.speedMs,0,500),round(value.glideMs,0,500),value.chromatic,
            std::clamp(port,1,MaxMidiPort),std::clamp(value.tonic,0,11),std::clamp(value.scale,0,3)};
}

// Per-slot resources are readied off the audio thread, including the dry
// alignment line. It runs even at 100% wet so a live Mix edit keeps phase.
class VoiceInsert {
public:
    void prepare(const Neptunia&,int);
    void retune(const Neptunia& p) noexcept {engine.setParameters(voiceParameters(p));}
    void continueFrom(VoiceInsert&) noexcept;
    void reset() noexcept;
    void process(float* audio,int count,float* dry,::neptunia::Telemetry&,
                 const MidiBlock*,int upstream,int blockOffset) noexcept;
private:
    ::neptunia::Engine engine;
    std::vector<float> line;
    size_t cursor{};
    int port{};
};
}
