// SPDX-License-Identifier: GPL-3.0-only
// Single-module .aypreset for AyPlug 2.2 hosts and offline factory writers.
// Not the project format, an executable locator, authorization, or RT code.
#pragma once
#include "ayplug.h"
#include "ay_sha256.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ayaori::preset {
using Bytes=std::vector<uint8_t>;
struct Media {
    std::string kind,sha256;
    bool operator==(const Media&) const = default;
};
struct Patch {
    Bytes state;
    Media media;
};

inline constexpr std::size_t max_bytes=16+127+64+AY_MAX_STATE+64;
namespace detail {
inline void require(bool valid,const char* why){
    if(!valid)throw std::invalid_argument(why);
}
// Match the ABI 2 manifest's lower-case reverse-DNS grammar exactly.
inline bool id_ok(std::string_view s){
    if(s.empty() || s.size()>127)return false;
    bool first=true;
    int dots=0;
    char previous=0;
    for(char c:s){
        bool lower=c>='a' && c<='z';
        if(first && !lower)return false;
        if(c=='.'){
            if(previous=='-')return false;
            ++dots;
        }else if(!lower && !(c>='0' && c<='9') && c!='-')return false;
        first=c=='.';previous=c;
    }
    return !first && previous!='-' && dots>=2;
}
inline bool sha_ok(std::string_view s){
    return s.size()==64 && std::all_of(s.begin(),s.end(),[](char c){
        return (c>='0' && c<='9') || (c>='a' && c<='f');
    });
}
inline constexpr std::array<std::string_view,5> kinds={"","sf2","nrb","kinu","bank"};
inline uint8_t kind_code(const Media& media){
    for(uint8_t n=0;n<kinds.size();++n){
        if(media.kind==kinds[n] && (n?sha_ok(media.sha256):media.sha256.empty()))return n;
    }
    throw std::invalid_argument("invalid preset media type or digest");
}
struct View {
    std::span<const uint8_t> state;
    Media media;
};
inline View parse(std::span<const uint8_t> bytes,std::string_view expectedId){
    require(id_ok(expectedId),"invalid target plug-in ID");
    require(bytes.size()>=16+1+1+64 && bytes.size()<=max_bytes,"invalid preset size");
    require(bytes[0]=='A' && bytes[1]=='Y' && bytes[2]=='P' && bytes[3]=='3' &&
            bytes[4]==1 && bytes[5]==1 && !bytes[6] && !bytes[7] &&
            !bytes[10] && !bytes[11],"unsupported preset format, schema or flags");
    const auto idLength=bytes[8],kind=bytes[9];
    const uint32_t length=uint32_t(bytes[12]) | uint32_t(bytes[13])<<8 |
                          uint32_t(bytes[14])<<16 | uint32_t(bytes[15])<<24;
    require(idLength && idLength<=127 && kind<kinds.size() && length && length<=AY_MAX_STATE,
            "invalid preset fields");
    const std::size_t payload=16+idLength+(kind?64:0);
    require(payload+length+64==bytes.size(),"truncated preset or trailing bytes");
    require(expectedId.size()==idLength &&
            std::equal(expectedId.begin(),expectedId.end(),bytes.begin()+16),
            "preset belongs to another plug-in");
    const auto hash=ay::digest(bytes.first(payload+length));
    require(std::equal(hash.begin(),hash.end(),bytes.end()-64),"damaged preset");
    Media media;
    if(kind){
        media.kind=kinds[kind];
        media.sha256.assign(bytes.begin()+16+idLength,bytes.begin()+payload);
        require(sha_ok(media.sha256),"invalid media digest");
    }
    return {bytes.subspan(payload,length),std::move(media)};
}
} // namespace detail

// Supply the approved processor ID and a complete successful save() result.
// Media, when present, references the already bound content, never a path.
inline Bytes encode(std::string_view id,std::span<const uint8_t> state,const Media& media={}){
    detail::require(detail::id_ok(id),"invalid plug-in ID");
    detail::require(!state.empty() && state.size()<=AY_MAX_STATE,"invalid preset state size");
    const auto kind=detail::kind_code(media);
    Bytes out{'A','Y','P','3',1,1,0,0,uint8_t(id.size()),kind,0,0,0,0,0,0};
    for(unsigned i=0;i<4;++i)out[12+i]=uint8_t(state.size()>>(8*i));
    out.reserve(16+id.size()+media.sha256.size()+state.size()+64);
    out.insert(out.end(),id.begin(),id.end());
    out.insert(out.end(),media.sha256.begin(),media.sha256.end());
    out.insert(out.end(),state.begin(),state.end());
    const auto sha=ay::digest(out);
    out.insert(out.end(),sha.begin(),sha.end());
    return out;
}

// No state is exposed by this query. It does not open or authorize media.
inline Media required_media(std::span<const uint8_t> bytes,std::string_view expectedId){
    return detail::parse(bytes,expectedId).media;
}

// Pass the target's actual, validated binding. Omission means *no* binding.
// Before commit use a fresh approved processor: bind, load, then save.
// Never reinterpret an invalid file as a raw patch or an older format.
inline Patch decode(std::span<const uint8_t> bytes,std::string_view expectedId,
                    const Media& bound={}){
    auto view=detail::parse(bytes,expectedId);
    detail::require(view.media==bound,"missing or mismatched preset media");
    return {Bytes(view.state.begin(),view.state.end()),std::move(view.media)};
}
} // namespace ayaori::preset
