// SPDX-License-Identifier: GPL-3.0-only
#include "project_info.hpp"
#include <cstdint>
#include <stdexcept>

namespace ayaori {
namespace {
uint32_t be(std::string_view data,size_t pos) noexcept {
    uint32_t n=0;
    for(int i=0;i<4;++i)n=(n<<8)|static_cast<unsigned char>(data[pos+i]);
    return n;
}
uint32_t crc32(std::string_view bytes) noexcept {
    static constexpr auto table=[]{
        std::array<uint32_t,256> t{};
        for(uint32_t n=0;n<256;++n){
            uint32_t c=n;
            for(int i=0;i<8;++i)c=c&1 ? 0xedb88320u^(c>>1):c>>1;
            t[n]=c;
        }
        return t;
    }();
    uint32_t crc=0xffffffff;
    for(unsigned char c:bytes)crc=table[(crc^c)&255]^(crc>>8);
    return ~crc;
}
// Validate the bounded, normalized PNG container once, not on every edit.
// Only truecolor images without embedded text, profiles or file paths are
// part of this wire. Decoding the actual pixels belongs to the desktop.
bool validCover(std::string_view data) noexcept {
    if(data.size()>CoverArt::MaxBytes || data.size()<45 ||
       !data.starts_with("\x89PNG\r\n\x1a\n") || data.substr(12,4)!="IHDR" ||
       be(data,8)!=13 || !be(data,16) || !be(data,20) ||
       be(data,16)>CoverArt::MaxSide || be(data,20)>CoverArt::MaxSide ||
       data[24]!=8 || (data[25]!=2 && data[25]!=6) || data[26] || data[27] || data[28])return false;
    bool image=false,physical=false;
    for(size_t p=8;p+12<=data.size();){
        const auto n=be(data,p);
        if(n>data.size()-p-12 || be(data,p+8+n)!=crc32(data.substr(p+4,n+4)))return false;
        const auto type=data.substr(p+4,4);
        if(p>8){
            if(type=="IDAT")image|=n>0;
            else if(type=="pHYs" && !physical && !image && n==9)physical=true;
            else if(type=="IEND")return image && !n && p+12==data.size();
            else return false;
        }
        p+=n+12;
    }
    return false;
}
}
CoverArt::CoverArt(std::string image) {
    if(!validCover(image))throw std::runtime_error("Invalid project cover PNG");
    bytes_=std::make_shared<const std::string>(std::move(image));
}
int CoverArt::width() const noexcept {return bytes_?int(be(*bytes_,16)):0;}
int CoverArt::height() const noexcept {return bytes_?int(be(*bytes_,20)):0;}
int CoverArt::depth() const noexcept {return bytes_?((*bytes_)[25]==6?32:24):0;}
}
