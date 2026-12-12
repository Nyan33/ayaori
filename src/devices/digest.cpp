// SPDX-License-Identifier: GPL-3.0-only
#include "digest.hpp"
#include <array>
#include <bit>
#include <algorithm>
#include <cstddef>

namespace ayaori::devices {
namespace {
// SHA-256 from FIPS 180-4, sections 4 and 6.2. The core stays independent of
// Qt/OpenSSL. Used only when preparing local assets, never from a stream.
using State = std::array<uint32_t, 8>;
constexpr std::array<uint32_t, 64> k{
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
void compress(State& state, const uint8_t* src) {
    using std::rotr;
    uint32_t w[64]{};
    for (int i=0; i<16; ++i)
        for (int j=0; j<4; ++j) w[i] = (w[i] << 8) | *src++;
    for (int i=16; i<64; ++i) {
        const auto x=w[i-15], y=w[i-2];
        w[i] = w[i-16] + (rotr(x,7)^rotr(x,18)^(x>>3))
             + w[i-7] + (rotr(y,17)^rotr(y,19)^(y>>10));
    }
    auto [a,b,c,d,e,f,g,h] = state;
    for (int i=0; i<64; ++i) {
        const auto t = h + (rotr(e,6)^rotr(e,11)^rotr(e,25)) + ((e&f)^(~e&g)) + k[i] + w[i];
        const auto s = (rotr(a,2)^rotr(a,13)^rotr(a,22)) + ((a&b)^(a&c)^(b&c));
        h=g; g=f; f=e; e=d+t; d=c; c=b; b=a; a=t+s;
    }
    const State result{a,b,c,d,e,f,g,h};
    for (int i=0; i<8; ++i) state[i] += result[i];
}
}

std::string sha256(std::span<const uint8_t> bytes) {
    State state{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    const uint64_t bits = uint64_t(bytes.size()) * 8;
    for (; bytes.size() >= 64; bytes = bytes.subspan(64)) compress(state, bytes.data());
    uint8_t tail[128]{};
    std::copy(bytes.begin(),bytes.end(),tail);
    tail[bytes.size()] = 0x80;
    const int n = bytes.size() < 56 ? 64 : 128;
    for (int i=0; i<8; ++i) tail[n-1-i] = uint8_t(bits >> (8*i));
    compress(state,tail);
    if (n == 128) compress(state,tail+64);
    std::string hex;
    hex.reserve(64);
    for (auto v : state)
        for (int shift = 28; shift >= 0; shift -= 4)
            hex += "0123456789abcdef"[(v >> shift) & 15];
    return hex;
}
} // namespace ayaori::devices
