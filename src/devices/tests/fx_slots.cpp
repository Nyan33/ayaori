// SPDX-License-Identifier: GPL-3.0-only
#include "../fx.hpp"
#include "check.hpp"
#include <iostream>
#include <set>
using namespace ayaori::devices;
int main() {
    FxBus bus;
    CHECK(bus.valid() && !bus.find(0) && !bus.first(Fx::Eq));
    const auto one=bus.append(Fx::Delay);
    CHECK(one>0 && bus.first(Fx::Delay)==one);
    auto& d=bus.get<Delay>(one);
    d.feedback=59; d.pingPong=true; bus.find(one)->mix=30;
    auto first=*bus.find(one);
    const auto copy=bus.duplicate(one);
    CHECK(copy!=one && bus.index(copy)==1 && bus.find(copy)->mix==30);
    CHECK(bus.get<Delay>(copy)==d);
    bus.get<Delay>(copy).feedback=15;
    bus.find(copy)->power(false);
    CHECK(*bus.find(one)==first);
    for (int i=2;i<10;++i) CHECK(bus.append(Fx::Delay));
    const auto added=bus.insert(4,Fx::Eq);
    CHECK(bus.count==11 && bus.index(added)==4 && bus.move(copy,10));
    CHECK(bus.entries[10].id==copy && bus.get<Delay>(copy).feedback==15);
    CHECK(bus.move(copy,0) && bus.index(one)==1 && *bus.find(one)==first);
    CHECK(bus.remove(added) && !bus.find(added) && bus.count==10 && bus.valid());
    for (int i=10;i<MaxFx;++i) CHECK(bus.append(Fx::Delay));
    auto all=bus;
    CHECK(bus.valid() && bus.full() && bus.count==16);
    CHECK(!bus.insert(2,Fx::Utility) && !bus.duplicate(one) && !bus.move(copy,-1));
    CHECK(!bus.remove(added) && !bus.move(copy,16) && !bus.replace(one,Fx(123)) && bus==all);
    auto replacement=bus.replace(one,Fx::Limiter);
    CHECK(replacement>one && bus.entries[1].type()==Fx::Limiter && !bus.find(one));
    CHECK(bus.remove(copy));
    const auto fresh=bus.append(Fx::Delay);
    CHECK(fresh>replacement && fresh!=copy && bus.valid());
    auto broken=bus;
    broken.entries[2].id=broken.entries[1].id;
    CHECK(!broken.valid());
    broken=bus;
    broken.nextId=fresh;
    CHECK(!broken.valid());
    broken=bus;
    broken.count=17;
    CHECK(!broken.valid());
    broken=bus;
    broken.entries[1].mix=101;
    CHECK(!broken.valid());
    std::cout << "16 bounded slots: insert, duplicate, move, replace, remove; "
                 "identity retained, no ID reuse or silent truncation\n";
}
