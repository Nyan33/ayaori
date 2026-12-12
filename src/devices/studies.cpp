// SPDX-License-Identifier: GPL-3.0-only
#include "studies.hpp"
#include "factory_bank.hpp"

namespace ayaori::devices {
Song studies() {
    auto s = demo();
    s.rack.instruments[2] = {true, SoundFont::parse(factoryBank()), 1, 7, -25};
    auto& lead = s.rack.bus[2];
    lead.utility = {true,false,-10,0,100};
    lead.equalizer.enabled = true;
    lead.equalizer.bands[0] = {Filter::LowCut, 86};
    lead.equalizer.bands[2] = {Filter::Bell, 370,-28,115};
    lead.equalizer.bands[4] = {Filter::Bell, 2100,36,95};
    lead.equalizer.bands[6] = {Filter::HighShelf, 8200,-19};
    lead.delay = {true,true,true,375,720,100,26,32};
    lead.reverb = {true,18,1380,54,14};
    auto& mix = s.rack.bus[Master];
    mix.equalizer.enabled = true;
    mix.equalizer.bands[0] = {Filter::LowCut, 32};
    mix.equalizer.bands[2] = {Filter::Bell, 280,-12,89};
    mix.equalizer.bands[6] = {Filter::HighShelf, 9800,13};
    mix.compressor = {true,-145,20,180,120,60,8};
    s.rack.limiter = {true,0,-10,100};
    return s;
}
}
