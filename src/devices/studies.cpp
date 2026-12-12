// SPDX-License-Identifier: GPL-3.0-only
#include "studies.hpp"
#include "factory_bank.hpp"

namespace ayaori::devices {
Song studies() {
    auto s = demo();
    s.rack.instruments[2] = {true, SoundFont::parse(factoryBank()), 1, 7, -25};
    auto& lead = s.rack.bus[2];
    lead.add(Utility{true,false,-10,0,100});
    auto& leadEq=lead.add(Equalizer{true});
    leadEq.bands[0] = {Filter::LowCut, 86};
    leadEq.bands[2] = {Filter::Bell, 370,-28,115};
    leadEq.bands[4] = {Filter::Bell, 2100,36,95};
    leadEq.bands[6] = {Filter::HighShelf, 8200,-19};
    lead.add(Delay{true,true,true,375,720,100,26,32});
    lead.add(Reverb{true,18,1380,54,14});
    auto& mix = s.rack.bus[Master];
    auto& mixEq=mix.add(Equalizer{true});
    mixEq.bands[0] = {Filter::LowCut, 32};
    mixEq.bands[2] = {Filter::Bell, 280,-12,89};
    mixEq.bands[6] = {Filter::HighShelf, 9800,13};
    mix.add(Compressor{true,-145,20,180,120,60,8});
    mix.add(Limiter{true,0,-10,100});
    return s;
}
}
