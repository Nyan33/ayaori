// SPDX-License-Identifier: GPL-3.0-only
#include "module.hpp"
#include <iostream>

int main(int argc,char** argv) try {
    ay::check(argc==3,"usage: ay-probe /absolute/path/Name.ayplug trusted-binary-sha256");
    ay::Module module(argv[1],argv[2]);
    ay::Instance synth(module,48000);
    auto& api=synth.api;
    auto state=synth.save();
    constexpr unsigned blocks=94;
    auto strike=[&](uint32_t id,std::vector<float>& audio) {
        float peak=0;
        for(unsigned b=0;b<blocks;b++) {
            AyEvent event{5,AY_ON,0,id,0,69,1,0};
            auto* buffer=audio.data()+b*2*AY_MAX_BLOCK;
            ay::check(api.render(synth.data,buffer,AY_MAX_BLOCK,&event,b==0?1:0)==AY_OK,"render");
            for(unsigned i=0;i<2*AY_MAX_BLOCK;i++) {
                auto sample=buffer[i];
                ay::check(std::isfinite(sample) && std::abs(sample)<=1,"out of range");
                peak=std::max(peak,std::abs(sample));
            }
        }
        return peak;
    };
    std::vector<float> first(2*AY_MAX_BLOCK*blocks),repeat(first.size());
    auto peak=strike(1,first);
    ay::check(peak>.0001f,"silent initial attack");
    // Restore into a dirty, still-sounding instance, not a never-started voice.
    ay::check(api.load(synth.data,state.data(),uint32_t(state.size()))==AY_OK,"load state");
    ay::check(synth.save()==state,"changed state");
    auto again=strike(2,repeat);
    ay::check(again>.0001f && first==repeat,"second attack differs after restore");
    api.reset(synth.data);
    float buffer[2*AY_MAX_BLOCK]{};
    ay::check(api.render(synth.data,buffer,AY_MAX_BLOCK,nullptr,0)==AY_OK,"reset");
    for(float v:buffer) ay::check(v==0,"reset leakage");
    std::cout<<api.name<<" ["<<ay::target<<"] ABI "<<api.abi<<": "<<api.lane_count
             <<" lanes, "<<api.param_count<<" parameters, "<<state.size()<<" state bytes, first peak "
             <<peak<<", restored peak "<<again<<", equal PCM, reset silent\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
