// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "state.hpp"
#include <filesystem>
#include <string_view>

namespace ayaori::devices {
std::string encodeRack(const State&);
State decodeRack(std::string_view& in, const std::filesystem::path* project, int schema);
void saveBanks(const State&, const std::filesystem::path& project);
}
