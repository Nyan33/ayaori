// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "host.hpp"
#include <future>
#include <functional>
namespace ayaori::sdk {

// Immutable host-owned storage. The published view contains no filesystem path.
class Bank final {
public:
    const std::string& key() const noexcept {return hex;}
    std::span<const uint8_t> bytes() const noexcept {return data;}
    const AyMediaV2& view() const noexcept {return ref;}
    // Read a user-selected local bank without writing a sidecar. The
    // host can validate the module against these bytes before committing.
    static std::shared_ptr<const Bank> read(const fs::path&,size_t limit=AY_MAX_MEDIA_V2);
    static std::shared_ptr<const Bank> copy(std::span<const uint8_t> source);
    Bank(const Bank&)=delete;
    Bank& operator=(const Bank&)=delete;
private:
    explicit Bank(State);
    State data;
    std::string hex;
    AyMediaV2 ref{};
    friend class MediaStore;
};
using BankPtr=std::shared_ptr<const Bank>;

// One owner per project directory. Keep futures on a control thread, not in DSP.
// The single worker drains a bounded queue. Join/reclamation are never RT work.
class MediaStore final {
public:
    explicit MediaStore(const fs::path& project,uint64_t quota=1024ull*1024*1024);
    ~MediaStore();
    MediaStore(const MediaStore&)=delete;
    MediaStore& operator=(const MediaStore&)=delete;
    std::future<BankPtr> import_file(fs::path selected);
    std::future<BankPtr> open(std::string key);
    std::future<BankPtr> persist(BankPtr);
private:
    struct Worker;
    std::unique_ptr<Worker> worker;
};
} // namespace ayaori::sdk
