// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Standalone, metadata-only adapter. No platform loader, Qt or hash reads.
namespace ayaori::sdk {
namespace fs=std::filesystem;
inline constexpr std::size_t manifest_limit=4096, directory_limit=4096;
enum class Status : std::uint32_t {
    ok=0, legacy=1, bad_path=2, missing_manifest=3, oversize=4, malformed=5,
    unsupported_abi=6, unsupported_target=7, missing_module=8, duplicate=9,
    io_error=10, too_many_entries=11
};
std::string_view reason(Status) noexcept;
std::string_view platform() noexcept;
struct Metadata {
    std::uint32_t abi=0;
    std::string id,name,vendor,version,role,target,module,sha256;
    std::uint32_t inputs=0,outputs=0;
    bool midi=false;
};
struct Result {
    fs::path package;
    Status status=Status::malformed;
    Metadata meta;
};
// Parse directly for storage adapters that cannot expose a filesystem path.
Result parse(std::string_view manifest,std::string_view target=platform());
Result inspect(const fs::path& package,std::string_view target=platform());
// One explicitly selected directory, one level. A result is NOT permission to load.
std::vector<Result> catalog(const fs::path& directory,std::string_view target=platform());
} // namespace ayaori::sdk
