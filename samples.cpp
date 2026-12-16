// SPDX-License-Identifier: GPL-3.0-only
#include "samples.hpp"
#include "src/devices/digest.hpp"
#include <bit>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace ayaori {
namespace {
constexpr size_t MaxFile=16*1024*1024;
void require(bool ok,const char* message="Invalid or truncated WAV file"){
    if(!ok)throw std::runtime_error(message);
}
uint32_t le(const uint8_t* b,int bytes) {
    uint32_t v=0;
    for(int i=0;i<bytes;++i)v|=uint32_t(b[i])<<(8*i);
    return v;
}
}
SamplePtr decodeWav(std::span<const uint8_t> bytes){
    require(bytes.size()<=MaxFile&&bytes.size()>=12);
    auto tag=[&](size_t i){return std::string_view(reinterpret_cast<const char*>(bytes.data()+i),4);};
    require(tag(0)=="RIFF"&&tag(8)=="WAVE","Expected a RIFF/WAVE file");
    auto size=le(bytes.data()+4,4);
    require(size>=4&&size<=bytes.size()-8);
    const size_t end=8+size;
    std::span<const uint8_t> format,audio;
    bool haveFormat=false,haveAudio=false;
    for(size_t offset=12;offset<end;){
        require(end-offset>=8);
        auto id=tag(offset);
        size_t length=le(bytes.data()+offset+4,4);
        offset+=8;
        require(length<=end-offset && (length%2==0 || length<end-offset));
        if(id=="fmt "){require(!haveFormat);format=bytes.subspan(offset,length);haveFormat=true;}
        if(id=="data"){require(!haveAudio);audio=bytes.subspan(offset,length);haveAudio=true;}
        offset+=length+(length&1);
    }
    require(format.size()>=16&&!audio.empty());
    auto f=format.data();
    auto encoding=le(f,2),channels=le(f+2,2),rate=le(f+4,4),byteRate=le(f+8,4);
    auto stride=le(f+12,2),bits=le(f+14,2);
    require(channels==1 || channels==2,"Only mono and stereo WAV are supported");
    require(rate>=8000 && rate<=192000,"WAV sample rate must be 8–192 kHz");
    if(encoding==0xfffe){ // WAVE_FORMAT_EXTENSIBLE, including WAV exports from FFmpeg
        require(format.size()>=40 && le(f+16,2)>=22 && 18+le(f+16,2)<=format.size());
        constexpr uint8_t suffix[]={0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
        require(std::equal(suffix,suffix+sizeof(suffix),f+28),"Unsupported WAV subtype");
        encoding=le(f+24,4);
        const auto validBits=le(f+18,2),mask=le(f+20,4);
        require(validBits>0 && validBits<=bits && (encoding!=3 || validBits==32));
        // PCM significant bits are left-aligned. Never reinterpret surround
        // or LFE data as a stereo pair. Zero means no channel assignment.
        require(!mask || (channels==1 ? mask==4 || mask==1 : mask==3),
                "Use mono or front left/right WAV audio");
    }
    require((encoding==1 && (bits==8 || bits==16 || bits==24 || bits==32)) ||
            (encoding==3 && bits==32),"Use uncompressed PCM or float32 WAV");
    int width=int(bits/8);
    require(stride==channels*width && byteRate==rate*stride && audio.size()%stride==0);
    size_t count=audio.size()/width;
    require(count<=MaxPcmSamples && count/channels<=rate*30,
            "Choose a shorter sample (up to 30 s, 2.88 million channel samples)");
    auto s=std::make_shared<Sample>();
    s->rate=int(rate);s->channels=int(channels);s->pcm.resize(count);
    for(size_t i=0;i<count;++i){
        auto v=le(audio.data()+i*width,width);
        if(encoding==3){
            float sample=std::bit_cast<float>(v);
            require(std::isfinite(sample),"WAV contains invalid float samples");
            s->pcm[i]=int16_t(std::clamp(std::lround(32768.f*std::clamp(sample,-1.f,1.f)),-32768L,32767L));
        }else if(bits==8)s->pcm[i]=int16_t((int(v)-128)*256);
        else s->pcm[i]=std::bit_cast<int16_t>(uint16_t(v>>(bits-16)));
    }
    return s;
}
static std::vector<uint8_t> readWaveBytes(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto len=f.tellg();
    require(len>=12 && len<=std::streamoff(MaxFile),"Choose a readable WAV up to 16 MiB");
    std::vector<uint8_t> data(static_cast<size_t>(len));
    f.seekg(0);
    require(bool(f.read(reinterpret_cast<char*>(data.data()),len)));
    return data;
}
SamplePtr readWav(const std::filesystem::path& path) {
    return decodeWav(readWaveBytes(path));
}
SamplePtr readSourceWav(const std::filesystem::path& path) {
    const auto bytes=readWaveBytes(path);
    auto sample=std::const_pointer_cast<Sample>(decodeWav(bytes));
    const auto value=std::filesystem::absolute(path).generic_u8string();
    sample->source.path.assign(value.begin(),value.end());
    sample->source.sha256=devices::sha256(bytes);
    sample->source.identity=devices::sha256({reinterpret_cast<const uint8_t*>(value.data()),value.size()});
    return sample;
}
}
