// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "sequence.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <initializer_list>
#include <string>
namespace tests {
using namespace ayaori::sdk;
inline void check(bool valid,const char* why){if(!valid)throw std::runtime_error(why);}
template<class F> void reject(F fn) {
    try{fn();}catch(const std::exception&){return;}
    throw std::runtime_error("expected rejection");
}
inline TrustedBuild trusted(const char* arg) {
    auto path=fs::canonical(arg);
    std::string pin;std::ifstream(path.parent_path()/(path.filename().string()+".sha256"))>>pin;
    return {path,pin};
}
template<class F> int run(int argc,char** argv,F fn) try {
    check(argc==4,"pass Reed, Trim and scratch paths");
    Module reed(trusted(argv[1])),trim(trusted(argv[2]));
    fn(reed,trim);return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
inline std::vector<float> render(Chain& chain,uint32_t frames,std::initializer_list<uint32_t> pattern={256}) {
    std::vector<float> out(frames*2);
    check(pattern.size()!=0,"empty block pattern");
    auto step=pattern.begin();
    for(uint32_t pos=0;pos<frames;){
        auto n=std::min(*step,frames-pos);
        check(n && n<=AY_MAX_BLOCK,"invalid test block size");
        auto result=chain.render(out.data()+2*pos,n);
        if(result!=AY_OK)
            throw std::runtime_error("process failed at frame "+std::to_string(pos)+
                                     ", block "+std::to_string(n)+", code "+std::to_string(result));
        pos+=n;if(++step==pattern.end())step=pattern.begin();
    }
    return out;
}
inline Events score(){
    Notes n;
    auto first=n.midi(17,0x90,69,100);
    n.midi(2100,0x91,76,80);
    n.glide(255,0,first,74,1750);
    n.midi(3800,0x80,69,0);
    n.midi(3800,0x90,69,25);
    n.midi(4400,0x91,76,0);
    n.events.push_back(panic(4900));
    n.events.push_back(automate(0,1001,.7f));
    n.events.push_back(automate(319,1001,.4f));
    return std::move(n.events);
}
}
