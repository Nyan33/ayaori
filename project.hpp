// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <filesystem>
#include <string>

namespace ayaori {
std::string encode(const Song&);
Song decode(std::string_view);
Song readSong(const std::filesystem::path&);
void saveSong(const Song&, const std::filesystem::path&);
void writeWav(const Plan&, const std::filesystem::path&);
}
