// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "module.hpp"
#include <bit>
namespace ay {
inline void wav(const fs::path& path,std::span<const float> audio,uint32_t rate) {
    check(!audio.empty() && audio.size()%2==0 && audio.size()<0x7ffffff0u && !fs::exists(path),
          "need a new WAV path and non-empty stereo data");
    std::ofstream out(path,std::ios::binary);
    auto u16=[&](uint16_t v){out.put(char(v));out.put(char(v>>8));};
    auto u32=[&](uint32_t v){u16(uint16_t(v));u16(uint16_t(v>>16));};
    auto size=uint32_t(audio.size()*2);
    out.write("RIFF",4);u32(size+36);out.write("WAVEfmt ",8);u32(16);
    u16(1);u16(2);u32(rate);u32(rate*4);u16(4);u16(16);out.write("data",4);u32(size);
    for(float sample:audio) {
        check(std::isfinite(sample),"bad PCM");
        u16(uint16_t(int16_t(std::lround(32767.f*std::clamp(sample,-1.f,1.f)))));
    }
    out.close();
    check(bool(out),"WAV write error");
}
}
