// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "export.hpp"
#include <cstdint>
#include <bit>
#include <cmath>
#include <ostream>

namespace ayaori::io {
// Render length is known before the first block, so non-seekable outputs
// need neither an in-memory copy nor a later patch to the RIFF size.
struct WaveHeader {
    bool fp;
    int bytes,stride,channels,rate,frames;
    uint64_t dataSize,pad,riffSize;
    bool rf64;
    WaveHeader(const ExportSpec& opts,int count,uint64_t trailingChunks=0) noexcept
        : fp(opts.encoding==Encoding::Float32),
          bytes(fp?4:opts.encoding==Encoding::Pcm24?3:2),
          stride(bytes*opts.channels),channels(opts.channels),rate(opts.rate),frames(count),
          dataSize(uint64_t(count)*stride),pad(dataSize&1),
          riffSize((fp?50:36)+dataSize+pad+trailingChunks),rf64(riffSize>UINT32_MAX) {}
    static int32_t pcm(float v,int depth) noexcept {
        if(depth==16)return quantize(v);
        return int32_t(std::clamp(std::lround(8388608.*std::clamp(v,-1.f,1.f)),-8388608L,8388607L));
    }
    void pack(std::span<const float> samples,char* dest) const noexcept {
        for(float v:samples){
            uint32_t bits=fp?std::bit_cast<uint32_t>(v):uint32_t(pcm(v,bytes*8));
            for(int j=0;j<bytes;++j){*dest++=char(bits&0xff);bits>>=8;}
        }
    }
    void write(std::ostream& out) const {
        auto put=[&](uint64_t x,int n){while(n--){out.put(char(x&0xff));x>>=8;}};
        if(rf64) {
            // EBU Tech 3306: ds64 comes first, its own 36 bytes count toward
            // the extended RIFF size. The sample count is in frames, not bytes.
            out<<"RF64";put(UINT32_MAX,4);out<<"WAVEds64";put(28,4);
            put(riffSize+36,8);put(dataSize,8);put(frames,8);put(0,4);
        } else {
            out<<"RIFF";put(riffSize,4);out<<"WAVE";
        }
        out<<"fmt ";put(fp?18:16,4);
        put(fp?3:1,2);put(channels,2);put(rate,4);put(rate*stride,4);
        put(stride,2);put(bytes*8,2);
        if(fp){put(0,2);out<<"fact";put(4,4);put(rf64?UINT32_MAX:uint32_t(frames),4);}
        out<<"data";put(rf64?UINT32_MAX:dataSize,4);
    }
};
}
