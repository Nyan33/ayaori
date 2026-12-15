// SPDX-License-Identifier: GPL-3.0-only
#include "output_codec.hpp"

namespace ui::bounce {
namespace {
QByteArray number(qsizetype value,int bytes=4,int shift=8,bool little=false){
    QByteArray result(bytes,0);
    for(int i=0;i<bytes;++i){
        result[little?i:bytes-1-i]=char(value&((1<<shift)-1));value>>=shift;
    }
    if(value)throw std::runtime_error("Metadata block is too large");
    return result;
}
QByteArray little(qsizetype n){return number(n,4,8,true);}
QByteArray syncsafe(qsizetype n){return number(n,4,7);}
}
bool Formats::valid() const{
    return count()>0 && (flacBits==16 || flacBits==24) && level>=0 && level<=8 &&
        (mp3Kbps==128 || mp3Kbps==160 || mp3Kbps==192 || mp3Kbps==256 || mp3Kbps==320) &&
        opusKbps>=32 && opusKbps<=512;
}
Tags::Tags(const ayaori::ProjectInfo* info){
    if(!info || !info->hasTags())return;
    if(!info->valid())throw std::runtime_error("Invalid project metadata");
    cover=info->cover;
    QByteArray entries;
    auto frame=[&](const char* name,const QByteArray& data){
        entries+=name;entries+=syncsafe(data.size());entries.append(2,'\0');entries+=data;
    };
    auto text=[&](const char* name,const QByteArray& data){frame(name,QByteArray(1,'\x03')+data);};
    constexpr std::array mp{"TIT2","TPE1","TALB","TPE2","TCON","TDRC"};
    constexpr std::array vorbis{"TITLE","ARTIST","ALBUM","ALBUMARTIST","GENRE","DATE"};
    for(size_t i=0;i<mp.size();++i){
        const auto& value=info->*ayaori::ProjectInfo::fields[i];
        if(value.empty())continue;
        auto raw=QByteArray::fromStdString(value);text(mp[i],raw);
        comments.emplaceBack(vorbis[i],raw);
    }
    auto pair=[&](const char* id,const char* key,const char* totalKey,int n,int total){
        if(!n)return;
        auto visible=QByteArray::number(n);comments.emplaceBack(key,visible);
        if(total){
            auto cap=QByteArray::number(total);comments.emplaceBack(totalKey,cap);visible+='/';visible+=cap;
        }
        text(id,visible);
    };
    pair("TRCK","TRACKNUMBER","TRACKTOTAL",info->track,info->tracks);
    pair("TPOS","DISCNUMBER","DISCTOTAL",info->disc,info->discs);
    if(cover){
        QByteArray art(1,'\x03');art+="image/png";art+='\0';art+='\x03';art+='\0';
        art.append(cover.png().data(),qsizetype(cover.png().size()));frame("APIC",art);
    }
    id3=QByteArray("ID3\4\0\0",6)+syncsafe(entries.size())+entries;
}
QByteArray Tags::riff() const{
    if(id3.isEmpty())return {};
    auto bytes="id3 "+little(id3.size())+id3;
    if(bytes.size()%2)bytes+='\0';
    return bytes;
}
QByteArray Tags::flac() const{
    if(id3.isEmpty())return {};
    // Native FLAC metadata blocks. The picture is NOT a base64 tag here.
    const QByteArray vendor="Ayaori";
    auto block=little(vendor.size())+vendor+little(comments.size());
    for(const auto& [key,value]:comments){
        const auto pair=key+'='+value;
        block+=little(pair.size());block+=pair;
    }
    auto result=QByteArray(1,char(cover?4:0x84))+number(block.size(),3)+block;
    if(cover){
        QByteArray picture=number(3)+number(9)+"image/png"+number(0)+number(cover.width())+
            number(cover.height())+number(cover.depth())+number(0)+number(qsizetype(cover.png().size()));
        picture.append(cover.png().data(),qsizetype(cover.png().size()));
        result+=char(0x86);result+=number(picture.size(),3);result+=picture;
    }
    return result;
}
}
