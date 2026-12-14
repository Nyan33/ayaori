// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "check.hpp"
#include <fstream>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main() {
    int schema=0;
    std::ifstream file("ayplug-v15.ayaori");
    const std::string fixture{std::istreambuf_iterator<char>(file),{}};
    const auto old=decode(fixture,&schema);
    CHECK(schema==15 && !old.rack.hasRouting() && encode(old)==fixture);
    CHECK(old.tracks[2].ay.binding && old.rack.bus[Master].first(Fx::Limiter));
    auto panned=old;
    panned.rack.routing.masterPan=14;
    CHECK(decode(encode(panned),&schema)==panned && schema==16);
    panned.rack.routing.masterPan=101;
    CHECK(!panned.valid());
    auto legacy=old;
    legacy.rack.routing.groups.front().name="Pre-Master";
    CHECK(legacy.rack.routing.connect(2,FirstBus,true));
    CHECK(decode(encode(legacy),&schema)==legacy && schema==16);
    CHECK(legacy.rack.removeBus(FirstBus));
    CHECK(!legacy.rack.routing.outputs[2]); // deletion must not introduce a dry path
    CHECK(legacy.rack.routing.connect(2,Master));
    CHECK(legacy==old && encode(legacy)==fixture);

    History h;
    h.song=Song::blank(130);
    CHECK(h.song.activate(2));
    const auto empty=h.song;
    auto& graph=h.song.rack.routing;
    constexpr int a=FirstBus,b=a+1,c=b+1,d=c+1;
    graph.groups[0]={"Pre-Master",62,false,true};
    graph.groups[1]={"Beats",98,true,false};
    graph.groups[2]={"声",100,false,true,7};
    graph.groups[3]={"Main",99,false,false};
    CHECK(graph.connect(2,b,true) && graph.connect(b,c,true));
    CHECK(graph.connect(c,d,true) && graph.connect(d,a,true));
    CHECK(graph.feeds(2,b) && !graph.feeds(2,Master) && graph.feeds(a,Master));
    const auto good=graph;
    CHECK(!graph.connect(a,b,true) && !graph.connect(a,a) && !graph.connect(c,b));
    CHECK(!graph.connect(-1,Master) && !graph.connect(2,3) && !graph.connect(Master,a));
    CHECK(graph==good);
    CHECK(h.song.rack.bus[a].append(Fx::Delay));
    CHECK(h.song.rack.bus[d].append(Fx::Neptunia));
    h.song.rack.bus[d].firstOf<Neptunia>().scale=3;
    CHECK(h.commit(empty));
    const auto routed=h.song;
    CHECK(h.undo() && h.song==empty && h.redo() && h.song==routed);
    const auto text=encode(routed);
    CHECK(text.find("\"rackSchema\":16")!=text.npos && text.find("\"ayplug\":[]")!=text.npos);
    CHECK(decode(text,&schema)==routed && schema==16 && encode(decode(text))==text);
    auto refuse=[&](std::string cut,std::string replacement) {
        auto bad=text;
        auto at=bad.find(cut);CHECK(at!=bad.npos);
        bad.replace(at,cut.size(),replacement);
        reject([&]{decode(bad);});
    };
    refuse("\"schema\":16","\"schema\":15");
    refuse("\"rackSchema\":16","\"rackSchema\":13");
    refuse(",\"ayplug\":[]","");
    refuse("\"outputs\":[1,1,4","\"outputs\":[0,1,4"); // inactive source
    refuse("\"outputs\":[1,1,4","\"outputs\":[1,1,32"); // unknown destination
    refuse("0,1,8,16,2]","0,4,8,16,2]"); // cycle in file
    refuse("0,1,8,16,2]","1,1,8,16,2]"); // Master is a sink
    refuse("5072652d4d6173746572","ff");
    refuse("\"masterPan\":50","\"masterPan\":-1");
    CHECK(h.song.removeTrack(2) && graph.outputs[2]==1 && h.song.valid());
    CHECK(h.song.rack.removeBus(d) && h.song.valid() && !graph.feeds(c,d) && !graph.connect(c,d));
    CHECK(h.song.rack.bus[d]==FxBus{});
    std::cout<<"Canonical v15, v16 with/without native bindings, four buses, undo, removal and invalid routes passed\n";
}
