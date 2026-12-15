// SPDX-License-Identifier: GPL-3.0-only
#include "../src/devices/ay_effect.hpp"
#include <iostream>
using namespace ayaori;
int main(int argc,char** argv) try {
    if(argc!=3)return 2;
    const auto mod=sdk::Module({argv[1],argv[2]});
    devices::AyEffect proc({},mod,48000,{});
    std::array<float,256*2> signal, audio;
    signal.fill(.25f);
    const devices::MidiEvent notes[]{
        {devices::MidiKind::NoteOn, 127, 17, 0, 7, 60, 127},
        {devices::MidiKind::NoteOn, 128, 17, 1, 7, 72, 127},
        {devices::MidiKind::NoteOff, 129, 17, 0, 7, 60, 0},
        {devices::MidiKind::NoteOff, 130, 17, 1, 7, 72, 0},
    };
    if(!proc.process(0,128,signal.data(),audio.data(),notes))return 3;
    for(int i=0;i<128;++i)if(audio[2*i]!=(i==127?.25f:0.f))return 4;
    if(!proc.process(128,128,signal.data(),audio.data(),notes,128))return 5;
    for(int i=0;i<128;++i)if(audio[2*i]!=(i<2?.25f:0.f))return 6;
    proc.reset();
    if(!proc.process(0,128,signal.data(),audio.data()))return 7;
    for(int i=0;i<128;++i)if(audio[2*i]!=0.f)return 8;
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
