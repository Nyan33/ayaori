// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_clip.hpp"

namespace ayaori {
// Private analysis plane. The original, immutable PCM remains the only media
// in the project. This optional, cropped, transient cache is never serialized.
using VocalBuffer=std::shared_ptr<const std::vector<float>>;
VocalBuffer vocalEnvelope(const SampleSlot& source,int shift);
}
