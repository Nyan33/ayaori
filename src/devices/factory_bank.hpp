// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "soundfont.hpp"

namespace ayaori::devices {
// Generates a small, redistributable SoundFont with two original waveforms.
// The player reads the same bytes as it would from a user's bank.
SoundFont::Bytes factoryBank();
}
