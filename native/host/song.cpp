// SPDX-License-Identifier: GPL-3.0-only
#include "song.hpp"
#include "project.hpp"
#include "wav.hpp"
#include <charconv>
#include <iostream>
static unsigned number(std::string_view text) {
    unsigned out=0;
    auto end=text.data()+text.size();
    auto [p,ec]=std::from_chars(text.data(),end,out);
    ay::check(ec==std::errc{} && p==end && out>0,"positive integer expected");return out;
}
int main(int argc,char** argv) try {
    ay::check(argc==8,"usage: ay-song /path/Name.ayplug trusted-sha project.ayaori track lane patch-id new.wav");
    ay::Module module(argv[1],argv[2]);
    int schema=0;
    auto song=ayaori::readSong(argv[3],&schema);
    ay::check(schema==1 || schema==2,"ay-song only supports v1/v2 projects");
    auto track=number(argv[4])-1,lane=number(argv[5])-1,patch=number(argv[6]);
    ay::check(track<3 && lane<module.api->lane_count,"track/lane");
    ay::Instance settings(module,48000);
    ay::check(module.api->patch(settings.data,lane,patch)==AY_OK,"patch not available on this lane");
    ay::SongRender render(module,song,int(track),lane,48000,settings.save());
    std::vector<float> out(2*render.length());
    for(unsigned i=0;i<render.length();i+=256) {
        auto n=std::min(256u,render.length()-i);
        ay::check(render.render(out.data()+2*i,n)==AY_OK,"render failed");
    }
    ay::wav(argv[7],out,48000);
    std::cout<<module.api->name<<" on track "<<track+1<<": "<<render.length()<<" frames\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
