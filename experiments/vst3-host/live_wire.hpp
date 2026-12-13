// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <limits>

// Local worker only. Fixed-size little-endian records, one request in flight.
namespace ayaori::keys {
inline constexpr uint32_t RateHz=48000, Magic=0x314b5941; // AYK1
inline constexpr uint16_t Frames=256;
inline constexpr uint8_t MaxEvents=32;
enum class Op:uint8_t { Pull=1, Quiet=2, Close=3 };
struct Hello {
    uint32_t magic=Magic, rate=RateHz;
    uint16_t frames=Frames,channels=2;
    uint32_t reserved=0;
    bool operator==(const Hello&) const=default;
};
struct Event { uint8_t key{},velocity{}; }; // zero velocity releases this pitch
struct Request {
    uint32_t magic=Magic,sequence{};
    Op op=Op::Pull;
    uint8_t count{};
    uint16_t reserved{};
    std::array<Event,MaxEvents> events{};
};
struct Packet {
    uint32_t magic=Magic,sequence{};
    std::array<float,Frames*2> stereo{};
};
static_assert(std::endian::native==std::endian::little && std::numeric_limits<float>::is_iec559);
static_assert(sizeof(Hello)==16 && sizeof(Request)==76 && sizeof(Packet)==2056);
}
