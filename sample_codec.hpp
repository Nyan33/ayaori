// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "samples.hpp"
#include <bit>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace ayaori::codec {
// RFC 4648, canonical padding, little-endian pairs. No reference is
// dereferenced from a project; samples move with the project itself.
inline constexpr std::string_view alphabet="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
inline void writePcm(std::ostream& out,const Sample& sample){
    uint32_t bits=0;int left=0;
    for(int16_t value:sample.pcm){
        for(int shift:{0,8}){
            bits=(bits<<8)|((uint16_t(value)>>shift)&255);left+=8;
            while(left>=6){left-=6;out.put(alphabet[(bits>>left)&63]);}
        }
    }
    if(left){
        out.put(alphabet[(bits<<(6-left))&63]);
        if(left==2)out.put('=');
        out.put('=');
    }
}
inline SamplePtr readPcm(int rate,int channels,std::string_view text) {
    auto valid=[](bool ok){if(!ok)throw std::runtime_error("Invalid embedded audio");};
    valid(!text.empty()&&text.size()%4==0&&text.size()<=((MaxPcmSamples*2+2)/3)*4);
    int pad=0;
    while(!text.empty()&&text.back()=='='){++pad;text.remove_suffix(1);}
    valid(pad<=2);
    size_t bytes=text.size()*6/8;
    valid(bytes>=2 && bytes%2==0 && bytes<=MaxPcmSamples*2);
    auto sample=std::make_shared<Sample>();
    sample->channels=channels;sample->rate=rate;sample->pcm.reserve(bytes/2);
    uint32_t bits=0;int left=0;uint16_t pair=0;
    bool high=false;
    for(char c:text){
        auto index=alphabet.find(c);
        valid(index!=std::string_view::npos);
        bits=(bits<<6)|uint32_t(index);left+=6;
        if(left<8)continue;
        left-=8;
        auto byte=uint16_t((bits>>left)&255);
        if(high)sample->pcm.push_back(std::bit_cast<int16_t>(uint16_t(pair|(byte<<8))));
        else pair=byte;
        high=!high;
    }
    valid(!high && left==2*pad && (bits&((1u<<left)-1u))==0 && sample->valid());
    return sample;
}
}
