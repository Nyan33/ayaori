// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdexcept>
#include <string>
#define CHECK(v) do { if (!(v)) throw std::runtime_error(std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #v); } while (false)
template<class F> void reject(F f) {
    try { f(); } catch (const std::exception&) { return; }
    throw std::runtime_error("Expected rejection");
}
