// SPDX-License-Identifier: GPL-3.0-only
#include "samples.hpp"
#include "engine.hpp"
#include "project.hpp"
#include "sample_codec.hpp"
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
static void extensibleWav(){
    for(int channels:{1,2})for(int bits:{8,16,24,32,0}){
        auto original=wave(channels,bits?bits:32,bits==0);
        auto bytes=original;
        // JUNK + pad puts the format body at offset 30.
        bytes[4]+=24;bytes[26]=40;bytes[30]=0xfe;bytes[31]=0xff;
        const uint8_t ext[]={22,0,uint8_t(bits?bits:32),0,uint8_t(channels==1?4:3),0,0,0,
                             uint8_t(bits?1:3),0,0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
        bytes.insert(bytes.begin()+46,std::begin(ext),std::end(ext));
        check(*decodeWav(bytes)==*decodeWav(original));
        if(bits==32){
            auto twentyFour=bytes;twentyFour[48]=24;
            check(*decodeWav(twentyFour)==*decodeWav(original));
        }
        for(int i:{26,42,46,48,50,54,57,58,66,69}){
            auto invalid=bytes;invalid[i]=255;check(rejects(invalid));
        }
        bytes[48]=0;check(rejects(bytes));
    }
}
int main(){
    extensibleWav();
    for(int channels:{1,2})for(int bits:{8,16,24,32,0}){
        auto bytes=wave(channels,bits?bits:32,bits==0);auto sample=decodeWav(bytes);
        check(sample->channels==channels && sample->frames()==4 && sample->rate==44100);
        check(sample->at(0,0)==-.5f && sample->at(2,1)==(channels==1?.5f:-.5f));
        check(sample->at(1.5,0)==.25f && sample->at(4,0)==0);
        for(size_t i=0;i<bytes.size();++i){
            auto shortFile=bytes;shortFile.resize(i);
            check(rejects(shortFile));
            if(shortFile.size()>=12){auto cut=shortFile;cut.at(4)=uint8_t(i-8);check(rejects(cut));}
        }
        auto bad=bytes;bad[16]=255;check(rejects(bad));
        bad=bytes;bad[30]=99;check(rejects(bad));
        bad=bytes;bad[42]=99;check(rejects(bad));
    }
    auto nan=wave(1,32,true);for(int i=0;i<4;i++)nan[nan.size()-1-i]=255;check(rejects(nan));
    check(rejects(wave(3,16,false)));
    auto source=std::make_shared<Sample>();
    source->channels=2;source->rate=24000;
    for(int t=0;t<4096;++t){
        source->pcm.push_back(int16_t((t%500)*50));
        source->pcm.push_back(-source->pcm.back());
    }
    Song song;
    auto& track=song.tracks[0];track.gain=100;
    track.sample={source,60};
    track.clips[0].notes={{song.nextId++,0,PPQ,72,127},{song.nextId++,PPQ,PPQ,60,127}};
    int version=0;
    auto old=readSong("v2.ayaori",&version);
    check(version==2 && old.automation.size()==1 && compile(old).frames==20*Rate);
    check(decode(encode(old),&version)==old && version==2);
    auto packed=encode(song);
    check(decode(packed,&version)==song && version==3 && encode(decode(packed))==packed);
    for(int count:{1,2,3,4,511}){
        auto shortSample=std::make_shared<Sample>(*source);shortSample->channels=1;shortSample->pcm.resize(count);
        old.tracks[1].sample={shortSample,55};
        check(decode(encode(old))==old);
    }
    for(auto invalid:{"","?!!!","A===","A=AA","AAE","AAH=","AA==","AAAA"}){
        bool failed=false;
        try{(void)codec::readPcm(48000,1,invalid);}catch(const std::runtime_error&){failed=true;}
        check(failed);
    }
    auto p=compile(song);
    std::vector<float> signal(100000),stem(signal.size()),blocks(signal.size());
    render(p,0,50000,signal.data());renderTrack(p,0,0,50000,stem.data());
    check(signal==stem && signal[2*100]==source->at(100,0) && signal[2*100+1]==-signal[2*100]);
    check(signal[2*(24000+100)]==source->at(50,0));
    check(signal[2*4096]==0.f && signal[2*(24000+8192)]==0.f);
    for(int i=0;i<50000;i+=137)render(p,i,std::min(50000-i,137),blocks.data()+2*i);
    check(signal==blocks);
    renderTrack(p,1,0,50000,stem.data());
    check(std::all_of(stem.begin(),stem.end(),[](float v){return v==0;}));
    auto balanced=song;balanced.tracks[0].balance=0;balanced.master=50;
    check(decode(encode(balanced))==balanced);
    auto pan=compile(balanced);render(pan,0,50000,blocks.data());
    renderTrack(pan,0,0,50000,stem.data());
    check(blocks[200]==signal[200]*.5f && blocks[201]==0.f && stem[200]==signal[200]);
    track.sample={};
    // An already published snapshot still owns the original PCM.
    render(p,0,50000,blocks.data());check(signal==blocks);
    render(compile(song),0,50000,blocks.data());check(signal!=blocks);
    std::puts("Sampler: root key, octave, source-rate conversion, stereo, end, seek, partition and stems OK");
    std::puts("WAV: PCM8/16/24/32 + float32 mono/stereo, odd chunks, truncation and invalid data OK");
}
