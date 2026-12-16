// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "state.hpp"
#include <filesystem>
#include <string_view>

namespace ayaori::devices {
// One local self-contained patch. No state outside the instrument is read.
inline constexpr std::size_t MaxPatchBytes=16*1024*1024;
std::string encodePatch(const Instrument&);
Instrument decodePatch(std::string_view);
std::string encodeRack(const State&,bool extended,int tracks,bool folder=false);
State decodeRack(std::string_view& in, const std::filesystem::path* project, int schema,int tracks);
void saveBanks(const State&, const std::filesystem::path& project);
}
