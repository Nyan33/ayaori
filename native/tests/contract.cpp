// SPDX-License-Identifier: GPL-3.0-only
#include "ayplug.h"
#include <cstddef>
#include <type_traits>
static_assert(std::is_standard_layout_v<AyApi> && sizeof(AyApi)==144);
static_assert(std::is_trivially_copyable_v<AyEvent> && sizeof(AyEvent)==32);
static_assert(offsetof(AyApi,render)==88 && sizeof(AyParam)==48);
static_assert(std::is_same_v<AyEntry, decltype(&ayaori_plugin)>);
int main(){return AY_MAX_BLOCK!=256 || AY_MAX_EVENTS!=256;}
