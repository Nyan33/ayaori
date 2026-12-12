/* SPDX-License-Identifier: GPL-3.0-only */
#include "ayplug.h"
#include <stddef.h>
_Static_assert(sizeof(float) == 4 && sizeof(AyEvent) == 32, "event layout");
_Static_assert(offsetof(AyEvent, value) == 20, "MIDI position");
_Static_assert(sizeof(void*) == 8, "ABI 1 targets are 64-bit");
_Static_assert(sizeof(AyApi) == 144 && offsetof(AyApi, render) == 88, "v1 ABI");
_Static_assert(sizeof(AyParam) == 48 && sizeof(AyLane) == 16 && sizeof(AyPatch) == 16, "descriptor layout");
static const AyApi* check(uint32_t abi) {
    static const AyApi a = { .abi=AY_ABI_VERSION, .size=sizeof(AyApi) };
    return abi == AY_ABI_VERSION ? &a : 0;
}
int main(void) {
    AyEntry entry = check;
    return !entry(1) || entry(0) || entry(2) || entry(1)->size != sizeof(AyApi);
}
