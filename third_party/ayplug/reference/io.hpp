// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "digest.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ay {
namespace fs=std::filesystem;
inline void check(bool valid,const char* text) {
    if (!valid) throw std::runtime_error(text);
}
#if defined(__ANDROID__) && defined(__aarch64__)
inline constexpr auto target="android-arm64", suffix=".so";
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
inline constexpr auto target="windows-x86_64", suffix=".dll";
#elif defined(__linux__) && defined(__x86_64__)
inline constexpr auto target="linux-x86_64", suffix=".so";
#elif defined(__linux__) && defined(__aarch64__)
inline constexpr auto target="linux-arm64", suffix=".so";
#else
#error "Unsupported target for the native plug-in experiment"
#endif

inline std::vector<uint8_t> readBounded(const fs::path& path, size_t limit) {
    check(!fs::is_symlink(path) && fs::is_regular_file(path), "expected regular file");
    auto size=fs::file_size(path);
    check(size>0 && size<=limit, "empty or oversized file");
    std::vector<uint8_t> data(size);
    std::ifstream input(path,std::ios::binary);
    check(bool(input.read(reinterpret_cast<char*>(data.data()),std::streamsize(size))) &&
          input.peek()==std::char_traits<char>::eof(),"read failed");
    return data;
}

} // namespace ay
