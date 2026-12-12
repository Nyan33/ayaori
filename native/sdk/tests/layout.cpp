// SPDX-License-Identifier: GPL-3.0-only
#include "layout.h"
#include <cstring>
int main() {
    AyEntryV2 entry=ayaori_plugin_v2;
    const auto* api=entry(2);
    return !api || entry(0) || entry(1) || entry(3) || api->size!=sizeof(AyPluginV2) ||
           std::strcmp(api->name,"C fixture");
}
