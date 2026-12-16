// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "samples.hpp"
#include <bit>
#include <charconv>
#include <limits>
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

// A linked take keeps the exact source duration when unavailable. The
// scheduler can render a silent block instead of dropping the placement.
// Unlike base64 PCM a tiny reference could otherwise request gigabytes.
struct SourceBudget {
    inline static thread_local SourceBudget* active=nullptr;
    SourceBudget* previous=active;
    size_t left;
    explicit SourceBudget(size_t maximum):left(maximum){active=this;}
    ~SourceBudget(){active=previous;}
};
inline void writeSource(std::ostream& out,const Sample& sample,bool linked){
    if(!linked || sample.source.sha256.empty()){writePcm(out,sample);return;}
    const auto& id=sample.source.sha256;
    if(id.size()!=64 || id.find_first_not_of("0123456789abcdef")!=id.npos)
        throw std::runtime_error("Invalid recording fingerprint");
    const auto& identity=sample.source.identity;
    if(identity.size()!=64 || identity.find_first_not_of("0123456789abcdef")!=identity.npos)
        throw std::runtime_error("Invalid recording identity");
    out<<'@'<<id<<':'<<identity<<':'<<sample.frames()<<':';
    // Never persist a machine path, even when the file is linked.
    std::string_view leaf=sample.source.label.empty()?sample.source.path:sample.source.label;
    leaf.remove_prefix(leaf.find_last_of("/\\")+1);
    constexpr std::string_view hex="0123456789abcdef";
    if(leaf.size()<=1024 && leaf.find(':')==leaf.npos &&
       std::none_of(leaf.begin(),leaf.end(),[](unsigned char c){return c<32 || c==127;}))
        for(unsigned char c:leaf)out<<hex[c>>4]<<hex[c&15];
}
inline SamplePtr readSource(int rate,int channels,std::string_view text){
    if(!text.starts_with('@'))return readPcm(rate,channels,text);
    const auto require=[](bool ok){if(!ok)throw std::runtime_error("Invalid recording link");};
    constexpr std::string_view hex="0123456789abcdef";
    require(text.size()>=68 && text[65]==':' && text.substr(1,64).find_first_not_of(hex)==text.npos);
    auto sample=std::make_shared<Sample>();
    auto& source=sample->source;
    source.sha256=text.substr(1,64);
    source.missing=true;
    text.remove_prefix(66);
    require(text.size()>=67 && text[64]==':' && text.substr(0,64).find_first_not_of(hex)==text.npos);
    source.identity=text.substr(0,64);text.remove_prefix(65);
    int frames=0;
    auto [p,ec]=std::from_chars(text.data(),text.data()+text.size(),frames);
    require(ec==std::errc{} && p<text.data()+text.size() && *p==':' && text.front()!='0' &&
            rate>=8000 && rate<=192000 && (channels==1 || channels==2) &&
            frames>0 && frames<=30*rate && frames<=MaxPcmSamples/channels);
    text.remove_prefix(p-text.data()+1);
    require(text.size()<=2048 && text.size()%2==0 && text.find_first_not_of(hex)==text.npos);
    for(size_t i=0;i<text.size();i+=2){
        const unsigned char c=static_cast<unsigned char>(16*hex.find(text[i])+hex.find(text[i+1]));
        require(c>=32 && c!=127 && c!='/' && c!='\\' && c!=':');
        source.path+=char(c);
    }
    const size_t count=size_t(frames)*channels;
    auto* budget=SourceBudget::active;
    require(budget && count<=budget->left);
    budget->left-=count;
    sample->channels=channels;sample->rate=rate;sample->pcm.resize(count);
    return sample;
}
}
