// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <span>
#include <string>

namespace ayaori::devices {
// Stable content address for local bank files. Not an authenticity guarantee.
std::string sha256(std::span<const uint8_t> bytes);
}
