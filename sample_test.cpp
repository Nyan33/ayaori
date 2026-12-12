// SPDX-License-Identifier: GPL-3.0-only
#include "samples.hpp"
#include <bit>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

using namespace ayaori;
static void check(bool result){if(!result)throw std::runtime_error("WAV sample test");}
static std::vector<uint8_t> wave(int channels,int bits,bool floating){
    std::vector<uint8_t> out;
    auto tag=[&](std::string t){out.insert(out.end(),t.begin(),t.end());};
    auto put=[&](uint32_t v,int n=4){while(n--){out.push_back(uint8_t(v));v>>=8;}};
    int frame=channels*(bits/8);
    tag("RIFF");put(0);tag("WAVE");tag("JUNK");put(1);put(11,2);tag("fmt ");put(16);
    put(floating?3:1,2);put(channels,2);put(44100);put(44100*frame);put(frame,2);put(bits,2);
    tag("data");put(4*frame);
    for(float sample:{-.5f,0.f,.5f,.25f})for(int c=0;c<channels;++c){
        float s=c?-sample:sample;
        if(floating)put(std::bit_cast<uint32_t>(s));
        else if(bits==8)put(uint8_t(s*128+128),1);
        else put(uint32_t(int32_t(std::ldexp(double(s),bits-1))),bits/8);
    }
    out[4]=uint8_t(out.size()-8);return out;
}
static bool rejects(const std::vector<uint8_t>& data){
    try{(void)decodeWav(data);return false;}catch(const std::runtime_error&){return true;}
}
int main(){
    for(int channels:{1,2})for(int bits:{8,16,24,32,0}){
        auto bytes=wave(channels,bits?bits:32,bits==0);auto sample=decodeWav(bytes);
        check(sample->channels==channels && sample->frames()==4 && sample->rate==44100);
        check(sample->at(0,0)==-.5f && sample->at(2,1)==(channels==1?.5f:-.5f));
        check(sample->at(1.5,0)==.25f && sample->at(4,0)==0);
        for(size_t i=0;i<bytes.size();++i){
            auto shortFile=bytes;shortFile.resize(i);
            check(rejects(shortFile));
            if(i>=12){shortFile.at(4)=uint8_t(i-8);check(rejects(shortFile));}
        }
        auto bad=bytes;bad[16]=255;check(rejects(bad));
        bad=bytes;bad[30]=99;check(rejects(bad));
        bad=bytes;bad[42]=99;check(rejects(bad));
    }
    auto nan=wave(1,32,true);for(int i=0;i<4;i++)nan[nan.size()-1-i]=255;check(rejects(nan));
    check(rejects(wave(3,16,false)));
    std::puts("WAV: PCM8/16/24/32 + float32 mono/stereo, odd chunks, truncation and invalid data OK");
}
