// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace ayaori {
// One short source per track. Preserve source pitch/rate/channel layout;
// normalize supported file encodings to a bounded, portable signed PCM16 block.
inline constexpr int MaxPcmSamples = 30*48000*2;
struct Sample {
    int rate=0,channels=0;
    std::vector<std::int16_t> pcm;
    struct Source {
        std::string path;    // UI-approved full path, or a label on unresolved sources
        std::string sha256;  // digest of the original encoded WAV, not normalized PCM
        bool missing=false;
        bool managed=false;
        std::string label;
        std::string identity;  // distinguishes different originals with equal bytes
    } source{};
    bool operator==(const Sample& b) const noexcept {
        // Legacy files embed PCM and have no provenance. A relink from
        // silence still counts as a change even for an all-zero recording.
        return rate==b.rate && channels==b.channels && source.missing==b.source.missing &&
               (!source.missing || (source.identity==b.source.identity && source.sha256==b.source.sha256)) &&
               pcm==b.pcm;
    }
    int frames() const noexcept {return channels>0?int(pcm.size()/channels):0;}
    bool valid() const noexcept {
        return rate>=8000 && rate<=192000 && (channels==1 || channels==2)
            && !pcm.empty() && pcm.size()<=MaxPcmSamples && pcm.size()%channels==0
            && frames()<=30*rate;
    }
    // Source is validated when loaded. Position is a fractional source frame.
    float at(double position,int channel) const noexcept {
        if(!(position>=0 && position<frames()))return 0;
        auto frame=int(position);
        int i=frame*channels+(channels==1?0:channel);
        float a=float(pcm[i]),b=frame+1<frames()?float(pcm[i+channels]):0.f;
        return (a+float(position-frame)*(b-a))/32768.f;
    }
};
using SamplePtr=std::shared_ptr<const Sample>;
SamplePtr decodeWav(std::span<const uint8_t> bytes);
SamplePtr readSourceWav(const std::filesystem::path& path);
SamplePtr readWav(const std::filesystem::path& path);
}
