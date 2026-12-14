// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace neptunia {

struct Parameters {
    float transposeSemitones = 0;
    float formantSemitones = 0;
    float correction = 1;
    float speedMs = 35;
    float glideMs = 25;
    bool chromatic = false;  // Legacy field name: enable automatic correction.
    int tonic = 0;           // C = 0 ... B = 11; ignored in Chromatic.
    int scale = 0;           // Chromatic, Major, Natural Minor, Harmonic Minor.
};
struct ParameterSpec {
    uint32_t id;
    const char* name;
    float low,high,initial;
};
inline constexpr std::array<ParameterSpec,8> parameterSpecs{{
    {8201,"Transpose",-12,12,0},
    {8202,"Formant",-12,12,0},
    {8203,"Correction",0,1,1},
    {8204,"Speed (ms)",0,500,35},
    {8205,"Glide (ms)",0,500,25},
    {8206,"Auto correction",0,1,0},
    {8207,"Tonic",0,11,0},
    {8208,"Scale",0,3,0}
}};

struct Telemetry {
    float inputHz = 0, targetHz = 0, appliedSemitones = 0, confidence = 0;
    bool voiced = false, noteActive = false;
    uint32_t latencyFrames = 0;
    int midiNote = -1;
    int chromaticNote = -1; // Active auto target before transpose, or -1.
};

// One owner. Send controls before the corresponding INPUT sample; the
// engine aligns them with audio internally. Publish telemetry to the GUI
// via the host's queue, never concurrently dereference a rendering object.
class Engine final {
public:
    Engine() noexcept;
    ~Engine();
    Engine(const Engine&)=delete;
    Engine& operator=(const Engine&)=delete;
    Engine(Engine&&) noexcept;
    Engine& operator=(Engine&&) noexcept;
    void swap(Engine& other) noexcept;

    // Control thread only: allocates and replaces internal storage on success.
    bool prepare(uint32_t rate) noexcept;
    static constexpr uint32_t latencyFor(uint32_t rate) noexcept {
        return rate>=8000 && rate<=192000 ? (rate*24u+999u)/1000u : 0u;
    }
    static constexpr uint32_t analysisHopFor(uint32_t rate) noexcept {
        return rate>=8000 && rate<=192000 ? (rate+125u)/250u : 0u;
    }
    uint32_t latencyFrames() const noexcept;
    std::size_t storageBytes() const noexcept;
    // Following operations do not allocate, lock or call out to the host.
    void reset() noexcept;  // clear notes and DSP state, retain parameters
    void panic() noexcept;  // release note stack at the next input sample
    void setParameters(const Parameters&) noexcept;
    Parameters parameters() const noexcept;
    void noteOn(uint32_t id,float midi,uint32_t lane=0) noexcept;
    void noteOff(uint32_t id,uint32_t lane=0) noexcept;
    void process(const float* stereoIn,float* stereoOut,uint32_t frames) noexcept;
    Telemetry telemetry() const noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
};
inline void swap(Engine& a,Engine& b) noexcept { a.swap(b); }
} // namespace neptunia
