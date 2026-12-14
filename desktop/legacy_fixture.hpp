// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "window.hpp"
#include "library.hpp"
#include "smoke_input.hpp"

namespace ui::workflow {
// Existing sessions can still contain these sources. Never inject test
// rows into the shared model or condition its behavior on a smoke flag.
inline bool legacySource(Window& w,const QString& id,int target=-1){
    if(target<0)target=w.freeTrack();
    if(target<0||target>=devices::Master)return false;
    const auto type=id=="kinu"?Device::Kinu:id=="factory"?Device::Factory:Device::Native;
    const QString name=id=="kinu"?"Kinu":id=="factory"?"Thread Studies":id=="drums"?"Drums":
                       id=="bass"?"Bass":id=="lead"?"Lead":id=="native"?"Track source":"";
    if(name.isEmpty())return false;
    w.install({id,name,"Compatibility",{},{},Role::Instrument,type,{}},target);
    pump();
    if(type==Device::Native){w.window()->activateWindow();w.setFocus();pump();}
    return w.song.tracks[target].active;
}
}
