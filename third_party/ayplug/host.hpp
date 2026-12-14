// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "aycheck_v2.h"
#include "catalog.hpp"
#include "ayeditor.h"
#include <memory>
#include <span>
#include <vector>

namespace ayaori::sdk {
using State=std::vector<uint8_t>;
class Bank;
struct Loaded;
class Instance;

// Explicit permission is local to this call. No constructors from catalog results,
// project references or a package's self-declared hash. Immutable inputs only.
struct TrustedBuild {
    fs::path package;
    std::string expected_sha256;
};
class Module {
public:
    explicit Module(const TrustedBuild&);
    const Metadata& metadata() const noexcept;
    const AyTelemetryV1* telemetry() const noexcept;
    const AyKeysV1* keys() const noexcept;
    const AyPluginV2& api() const noexcept;
private:
    std::shared_ptr<const Loaded> code;
    friend class Instance;
};
class Instance {
public:
    const uint32_t sample_rate;
    Instance(const Module&,uint32_t rate);
    ~Instance();
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    const AyPluginV2& api() const noexcept;
    const AyKeysV1* keys() const noexcept;
    // Control/worker only. Keep an instance exclusively owned by one thread.
    float get(uint32_t id) const;
    bool set(uint32_t id,float value);
    State save() const;
    bool load(std::span<const uint8_t> bytes);
    bool bind(std::shared_ptr<const Bank> bank);

    // Just these functions run in the audio callback.
    void reset() noexcept;
    int32_t process(const AyBlockV2& block) noexcept;
    uint32_t capture(std::span<uint8_t>) const noexcept;
private:
    std::shared_ptr<const Loaded> code;
    std::shared_ptr<const Bank> media;
    void* data=nullptr;
};
}
