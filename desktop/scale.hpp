// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../automation.hpp"
#include <algorithm>
#include <array>
#include <initializer_list>

namespace ui {
// Order is the schema-10 scaleMode wire ID; append, never reorder.
struct Mode { const char* name; unsigned degrees; };
constexpr unsigned degrees(std::initializer_list<int> values) {
    unsigned mask=0;
    for(int value:values)mask|=1u<<value;
    return mask;
}
inline constexpr std::array<Mode,16> modes{{
    {"Chromatic",0xfff},
    {"Major",degrees({0,2,4,5,7,9,11})},
    {"Minor",degrees({0,2,3,5,7,8,10})},
    {"Harmonic minor",degrees({0,2,3,5,7,8,11})},
    {"Melodic minor",degrees({0,2,3,5,7,9,11})},
    {"Dorian",degrees({0,2,3,5,7,9,10})},
    {"Phrygian",degrees({0,1,3,5,7,8,10})},
    {"Lydian",degrees({0,2,4,6,7,9,11})},
    {"Mixolydian",degrees({0,2,4,5,7,9,10})},
    {"Locrian",degrees({0,1,3,5,6,8,10})},
    {"Major pentatonic",degrees({0,2,4,7,9})},
    {"Minor pentatonic",degrees({0,3,5,7,10})},
    {"Blues",degrees({0,3,5,6,7,10})},
    {"Whole tone",degrees({0,2,4,6,8,10})},
    {"Phrygian dominant",degrees({0,1,4,5,7,8,10})},
    {"Hirajoshi",degrees({0,2,3,7,8})}
}};
struct Scale {
    int root,mode;
    bool snap;
    int firstCommand=-1,lastCommand=-1;
    constexpr bool command(int pitch) const{
        return firstCommand>=0 && pitch>=firstCommand && pitch<=lastCommand;
    }
    static constexpr int low=ayaori::LowestKey,high=ayaori::HighestKey;
    constexpr bool contains(int pitch) const{
        return pitch>=low && pitch<=high && (modes[mode].degrees&(1u<<((pitch-root)%12)));
    }
    constexpr bool tonic(int pitch) const{return mode && pitch%12==root;}
    constexpr int nearest(int pitch,int direction=0) const{
        pitch=std::clamp(pitch,low,high);
        if(!snap || !mode || command(pitch))return pitch;
        const int sign=direction>0?1:-1;
        for(int d=0;d<12;++d){
            if(!command(pitch+d*sign) && contains(pitch+d*sign))return pitch+d*sign;
            if(!command(pitch-d*sign) && contains(pitch-d*sign))return pitch-d*sign;
        }
        return pitch;
    }
    // Time-only edits must preserve even intentionally out-of-key notes.
    constexpr int drag(int from,int semitones) const{
        return semitones?nearest(from+semitones,semitones):from;
    }
    // Arrow keys advance by one scale degree, not a repeatedly rejected
    // semitone. Shift+arrow still moves an octave.
    constexpr int nudge(int from,int semitones) const{
        if(!semitones)return from;
        // An octave transpose must neither change a command nor silently
        // convert music to a command. Single-step edits remain chromatic.
        if(command(from))return semitones==1 || semitones==-1 ?
            std::clamp(from+semitones,low,high) : from;
        if(semitones==12 || semitones==-12){
            const auto to=from+semitones;
            return to<low || to>high || command(to) ? from : to;
        }
        if(!snap || !mode || (semitones!=1 && semitones!=-1))return drag(from,semitones);
        for(int pitch=from+semitones;pitch>=low && pitch<=high;pitch+=semitones)
            if(!command(pitch) && contains(pitch))return pitch;
        return from;
    }
};
}
