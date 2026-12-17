// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ay_instrument.hpp"
#include <QObject>
#include <QVariant>

namespace ui {
// AyPlug 2.2 has no note-name service. Use the released instrument's ID and
// published MIDI addresses, never its user-editable track name or slot.
inline bool hasForgeMap(const ayaori::AySource& source){
    return source.binding && source.binding->id=="org.ayaori.blanc-forge";
}
// This is an editor view option, not project data.
inline bool drumNamesVisible(const QObject& roll){return !roll.property("hideDrumNoteNames").toBool();}
inline QString forgeKeyName(int pitch){
    // Published 1.0.x kit.hpp (regular strikes) and spatial.hpp (hit position).
    static constexpr const char* strikes[]{
        "Kick L","Kick","Snare cross-stick","Snare",nullptr,"Snare rimshot","Low floor tom",
        "Closed hi-hat","High floor tom","Pedal hi-hat","Low rack tom","Open hi-hat",
        "Mid rack tom","High rack tom","Crash L","Top rack tom","Ride bow","China",
        "Ride bell",nullptr,"Splash",nullptr,"Crash R",nullptr,"Ride edge","Half-open hi-hat",
        "Choke crash L","Choke crash R","Choke China","Choke ride","Choke splash","Choke hi-hat"
    };
    static_assert(std::size(strikes)==66-35+1);
    if(pitch>=35 && pitch<=66){
        const auto* name=strikes[pitch-35];
        return name?QString::fromLatin1(name):QString();
    }
    if(pitch>=67 && pitch<=120){
        static constexpr const char* heads[]{"Kick","Snare","Top rack","Low rack","High floor","Low floor"};
        static constexpr const char* points[]{"center","mid R","mid far","mid L","mid near",
                                              "edge R","edge far","edge L","edge near"};
        const int address=pitch-67;
        return QString::fromLatin1(heads[address/9])+" "+QString::fromLatin1(points[address%9]);
    }
    if(pitch>=121 && pitch<=126){
        static constexpr const char* plates[]{"Hi-hat","Crash L","Ride","China","Crash R","Splash"};
        return QString::fromLatin1(plates[pitch-121])+" inner bow";
    }
    return {};
}
}
