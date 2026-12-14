// SPDX-License-Identifier: GPL-3.0-only
#include "../fx.hpp"
#include "check.hpp"
#include <iostream>
#include <set>
using namespace ayaori::devices;
int main() {
    std::set<std::string_view> keys;
    for (const auto& fx:FxCatalog) {
        CHECK(!fx.key.empty() && !fx.name.empty() && !fx.category.empty());
        CHECK(keys.insert(fx.key).second && fx.latencyFrames==(fx.type==Fx::Neptunia?1152:0));
        CHECK(describeFx(fx.key)==&fx && describeFx(fx.type)==&fx);
        Slot s{7,100,fx.make()};
        CHECK(s.type()==fx.type && s.enabled() && s.valid());
        auto other=s;
        other.power(false);
        CHECK(!other.enabled() && other.valid() && s.enabled());
        other.mix=-1; CHECK(!other.valid());
        other.mix=101; CHECK(!other.valid());
        std::cout << fx.category << ": " << fx.name << " [" << fx.key << "]\n";
    }
    CHECK(keys.size()==7 && keys.contains("neptunia"));
    for(auto key:{"sf2","ginny","nessie","dummy.vst3","module.ayplug","external",""})
        CHECK(!describeFx(key));
    CHECK(!describeFx(Fx(0)) && !describeFx(Fx(8)));
    std::cout << "7 enabled built-ins, no instruments or unhosted modules in FX\n";
}
