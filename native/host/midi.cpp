// SPDX-License-Identifier: GPL-3.0-only
#include "midi.hpp"
#include "wav.hpp"
#include <iostream>

int main(int argc,char** argv) try {
    ay::check(argc==6,"usage: ay-midi /path/Name.ayplug trusted-sha new.mid patch.aypreset new.wav");
    ay::Module module(argv[1],argv[2]);
    auto song=ay::readMidi(ay::readBounded(argv[3],ay::maxMidiBytes),*module.api);
    ay::NativeSource source(module,48000,std::move(song.score),ay::readBounded(argv[4],AY_MAX_STATE));
    std::vector<float> out(2*song.frames);
    for(uint32_t pos=0;pos<song.frames;pos+=AY_MAX_BLOCK) {
        auto n=std::min(AY_MAX_BLOCK,song.frames-pos);
        ay::check(source.render(out.data()+2*pos,n)==AY_OK,"MIDI render failed");
    }
    ay::wav(argv[5],out,48000);
    std::cout<<module.api->name<<": "<<song.strikes<<" notes, "<<std::popcount(song.lanes)
        <<" lanes, "<<song.steals<<" stolen, "<<song.ignored<<" unsupported MIDI events skipped, "
        <<song.frames<<" frames\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
