// SPDX-License-Identifier: GPL-3.0-only
#include "../player.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main() {
    for (int t=0;t<3;++t) {
        Song s;
        s.tracks[t].clips[0].notes.push_back({s.nextId++,0,PPQ,57,90});
        auto& fx=s.rack.bus[t];
        auto& master=s.rack.bus[Master];
        std::vector<float> control(2*Rate),processed(control.size());
        Stream(s).render(0,Rate,control.data());
        CHECK(*std::max_element(control.begin(),control.end())>.001f);
        const int key=fx.append(Delay{true,false,false,70,720,0,100,0});
        const int atMaster=master.append(Delay{true,false,false,130,720,0,100,0});
        Stream stream(s);
        stream.render(0,Rate,processed.data());
        const int first=Rate/5*2;
        CHECK(std::all_of(processed.begin(),processed.begin()+first,[](float x){return x==0;}));
        CHECK(std::equal(processed.begin()+first,processed.end(),control.begin()));
        const auto& meters=stream.player.meters().bus;
        CHECK(meters[t].find(key)->left>0 && meters[Master].find(atMaster)->left>0);
        for (int u=0;u<3;++u) if (t!=u) CHECK(meters[u].left==0 && !meters[u].find(key));
        fx.find(key)->power(false);
        master.find(atMaster)->mix=0;
        Stream(s).render(0,Rate,processed.data());
        CHECK(processed==control);
    }
    std::cout << "Each track: 70 ms + master: 130 ms, independently measured slot peaks and dry parity\n";
}
