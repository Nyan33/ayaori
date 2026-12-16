// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <filesystem>
#include <string>
#include <string_view>

namespace ayaori {
std::string encode(const Song&);
Song decode(std::string_view,int* schema=nullptr);
Song readSong(const std::filesystem::path&,int* schema=nullptr);
void saveSong(const Song&, const std::filesystem::path&);
// Private worker snapshots never consult desktop links or the project folder.
void saveFolderSong(const Song&,const std::filesystem::path&,const std::filesystem::path& previous);
void saveWorkerSnapshot(const Song&,const std::filesystem::path&);
void writeWav(const Plan&, const std::filesystem::path&);
}
