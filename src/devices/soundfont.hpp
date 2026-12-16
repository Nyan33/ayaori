// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace ayaori::devices {

// SoundFont 2.0–2.04 uncompressed PCM base layer. All file parsing,
// zone resolution and indexing happen on the control/loader thread.
class SoundFont final {
public:
    using Bytes = std::vector<uint8_t>;
    using Ptr = std::shared_ptr<const SoundFont>;
    static constexpr size_t MaxFileBytes = 256u * 1024 * 1024;
    struct Region {
        int keyLo, keyHi, velLo, velHi;
        int first, end, loopFirst, loopEnd;
        int rate, root, tune, scale, loopMode, keyOverride, velOverride, exclusive;
        int delay, attack, hold, decay, release, sustain, keyHold, keyDecay;
        int pan, attenuation;
        bool matches(int key, int velocity) const noexcept {
            return key >= keyLo && key <= keyHi && velocity >= velLo && velocity <= velHi;
        }
    };
    struct Preset {
        int bank, program;
        std::string name;
        std::vector<Region> zones;
    };
    static Ptr parse(Bytes file);
    static Ptr unavailable(std::string digest,int bank,int program);
    bool missing() const noexcept {return file.empty();}
    const std::filesystem::path& sourcePath() const noexcept {return original;}
    static Ptr load(const std::filesystem::path&);
    const std::string& name() const noexcept { return label; }
    const std::vector<Preset>& presets() const noexcept { return patches; }
    const Preset* find(int bank, int program) const noexcept;
    const std::string& digest() const noexcept { return hash; }
    std::span<const uint8_t> bytes() const noexcept { return file; }
    // Only with indices checked at load time and by the voice cursor.
    float sample(int index) const noexcept {
        const auto* p = file.data() + pcmOffset + 2 * size_t(index);
        return static_cast<int16_t>(p[0] | (uint16_t(p[1]) << 8)) / 32768.f;
    }
private:
    SoundFont()=default;
    std::filesystem::path original;
    explicit SoundFont(Bytes source);
    Bytes file;
    size_t pcmOffset = 0;
    std::string label, hash;
    std::vector<Preset> patches;
};

} // namespace ayaori::devices
