// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdint>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string_view>

namespace ayaori {
inline bool hasControlBindings(const Song& song){
    return std::any_of(song.automation.begin(),song.automation.end(),
                       [](const auto& clip){return bound(clip.target);});
}
namespace controlWire {
// The project grammar already uses lower-case hex for UTF-8 track names.
// Binary64 stored high-nibble first is exact, locale-independent and
// independent of host endian. This wire contains no runtime plug-in state.
static_assert(sizeof(double)==8 && std::numeric_limits<double>::is_iec559);
inline constexpr char digits[]="0123456789abcdef";
inline void label(std::ostream& out,std::string_view text){
    out<<'"';
    for(unsigned char c:text)out<<digits[c>>4]<<digits[c&15];
    out<<'"';
}
inline void scalar(std::ostream& out,double value){
    const auto bits=std::bit_cast<uint64_t>(value);
    out<<'"';
    for(int shift=60;shift>=0;shift-=4)out<<digits[(bits>>shift)&15];
    out<<'"';
}
struct Reader {
    std::string_view text;
    const char* message="Invalid automation binding";
    void require(bool ok) const {
        if(!ok)throw std::runtime_error(message);
    }
    void token(std::string_view expected){
        require(text.starts_with(expected));
        text.remove_prefix(expected.size());
    }
    template<class Integer=int> Integer number(){
        require(!text.empty() && text.front()>='0' && text.front()<='9');
        Integer n{};
        auto [p,ec]=std::from_chars(text.data(),text.data()+text.size(),n);
        require(ec==std::errc{} && (text.front()!='0' || p==text.data()+1));
        text.remove_prefix(p-text.data());
        return n;
    }
    unsigned nibble(){
        require(!text.empty());
        const auto c=text.front();text.remove_prefix(1);
        if(c>='0' && c<='9')return unsigned(c-'0');
        require(c>='a' && c<='f');return unsigned(c-'a'+10);
    }
    std::string bytes(size_t limit=192){
        token("\"");
        std::string result;
        while(!text.starts_with('"')){
            require(result.size()<limit);
            const auto upper=nibble();
            result.push_back(char((upper<<4)|nibble()));
        }
        token("\"");
        return result;
    }
    double real(){
        token("\"");
        uint64_t value=0;
        for(int i=0;i<16;++i)value=(value<<4)|nibble();
        token("\"");
        require((value&UINT64_C(0x7ff0000000000000))!=UINT64_C(0x7ff0000000000000));
        return std::bit_cast<double>(value);
    }
};
}
inline void writeControlBindings(std::ostream& out,const std::vector<Automation>& curves){
    out<<"{\"version\":1,\"clips\":[";
    bool first=true;
    for(const auto& clip:curves){
        if(!bound(clip.target))continue;
        const auto& k=clip.target.key;
        const auto& info=clip.info;
        if(!first)out<<',';
        first=false;
        out<<'['<<clip.id<<','<<int(k.kind)<<','<<k.owner<<','<<int(k.device)
           <<','<<k.instance<<','<<k.type<<','<<k.parameter<<','<<k.orphan<<','<<info.steps<<',';
        controlWire::scalar(out,info.minimum);out<<',';
        controlWire::scalar(out,info.maximum);out<<',';
        controlWire::scalar(out,info.initial);out<<',';
        controlWire::label(out,info.name);out<<',';
        controlWire::label(out,info.unit);out<<',';
        controlWire::label(out,info.identity);out<<',';
        controlWire::label(out,info.source);out<<']';
    }
    out<<"]}";
}
inline void readControlBindings(std::string_view& in,std::vector<Automation>& curves){
    // Each binding is under 1.5 KiB. No count is taken from the section:
    // walk the playlist once, requiring precisely one entry per bound clip
    // and in the very same order. Parsing cannot open or query plug-ins.
    constexpr auto maxBytes=std::size_t(MaxPlaylistClips)*1536+32;
    auto size=std::min(in.size(),maxBytes);
    controlWire::Reader r{in.substr(0,size)};
    r.token("{\"version\":1,\"clips\":[");
    bool first=true;
    for(auto& clip:curves){
        if(!bound(clip.target))continue;
        if(!first)r.token(",");
        first=false;
        r.token("[");r.require(r.number()==clip.id);
        auto& k=clip.target.key;
        r.token(",");k.kind=OwnerKind(r.number());
        r.token(",");k.owner=r.number();
        r.token(",");k.device=DeviceKind(r.number());
        r.token(",");k.instance=r.number();
        r.token(",");k.type=r.number();
        r.token(",");k.parameter=r.number<uint32_t>();
        r.token(",");k.orphan=r.number();
        auto& info=clip.info;
        r.token(",");info.steps=r.number();
        r.token(",");info.minimum=r.real();
        r.token(",");info.maximum=r.real();
        r.token(",");info.initial=r.real();
        r.token(",");info.name=r.bytes();
        r.token(",");info.unit=r.bytes(48);
        r.token(",");info.identity=r.bytes();
        r.token(",");info.source=r.bytes();
        r.token("]");
        r.require(clip.valid());
    }
    r.require(!first);
    r.token("]}");
    in.remove_prefix(size-r.text.size());
    // Song::valid checks owners, slots, orphan status, collisions, plugin
    // identities and consistency across the fully assembled section.
}
inline void writeControlBindings(std::ostream& out,const Song& song){writeControlBindings(out,song.automation);}
inline void readControlBindings(std::string_view& in,Song& song){readControlBindings(in,song.automation);}
}
