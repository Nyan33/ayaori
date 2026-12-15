// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include <iostream>
#include <stdexcept>
using namespace ayaori;
#define CHECK(test) do{if(!(test))throw std::runtime_error("Failed: " #test);}while(false)

int main(int argc,char** argv){
    Song song;
    const auto legacy=encode(song);
    CHECK(song.info.empty() && !song.info.showCard() && !song.info.hasTags());
    CHECK(encode(decode(legacy))==legacy && legacy.starts_with("{\"schema\":2,"));
    song.tracks[0].clips[0].notes.push_back({song.nextId++,0,240,64,100});
    song.tracks[0].clips[0].notes.back().colorGroup=1;
    const auto grouped=encode(song);
    CHECK(grouped.starts_with("{\"schema\":17,") && grouped.find("projectInfo")==std::string::npos);
    auto& p=song.info;
    p.notes="private \n🎸\t「編曲」";
    CHECK(p.showCard() && !p.hasTags() && decode(encode(song))==song);
    p.card=ProjectInfo::Card::Never;
    p.title="夜の道";p.artist="Zoë & Þór";p.albumArtist="Эхо";p.album="V.2";p.genre="Jazz";
    p.date="2026-09-10";p.track=2;p.tracks=12;p.disc=1;p.discs=2;
    constexpr char png[]="\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\0\1\0\0\0\2\10\2\0\0\0\x16\xe3\x21\x70"
        "\0\0\0\x10IDAT\x78\x9c\x63\xf8\x2f\x15\xc1\xc4\xc0\xc0\0\0\x09\x5d\x01\x74\x7f\x83\x55\x42"
        "\0\0\0\0IEND\xae\x42\x60\x82";
    p.cover=CoverArt(std::string(png,sizeof(png)-1));
    CHECK(p.cover.width()==1 && p.cover.height()==2 && p.cover.depth()==24 && !p.showCard());
    auto copy=song;CHECK(copy.info.cover.png().data()==p.cover.png().data());
    const auto bytes=encode(song);
    CHECK(decode(bytes)==song && encode(decode(bytes))==bytes);
    CHECK(bytes.find("\"projectInfo\"")>bytes.find("\"noteGroups\""));
    if(argc==2)saveSong(song,argv[1]);
    auto reject=[&](std::string old,std::string bad){
        auto corrupt=bytes;
        auto at=corrupt.find(old);CHECK(at!=std::string::npos);corrupt.replace(at,old.size(),bad);
        try{(void)decode(corrupt);}catch(const std::runtime_error&){return;}
        throw std::runtime_error("Accepted invalid field: "+bad);
    };
    reject("\"card\":2","\"card\":3");reject("2,12,1,2]","2,1,1,2]");
    reject("89504e47","89504e46");reject("ae426082","ae426083");
    reject("\"tags\":[\"","\"tags\":[\"00");reject("\"tags\":[\"","\"tags\":[\"ef");
    reject("\"projectInfo\":{\"version\":1","\"projectInfo\":{\"version\":2");
    reject("\"projectInfo\"","\"unknown\"");
    reject("\"notes\":\"","\"notes\":\""+std::string(2*ProjectInfo::MaxNotes+2,'1'));
    p.cover={};CHECK(!decode(encode(song)).info.cover);
    p.title="new\nline";CHECK(!song.valid());p.title="   ";CHECK(!song.valid());
    p={};CHECK(encode(song)==grouped);
    p.card=ProjectInfo::Card::Never;CHECK(!decode(encode(song)).info.showCard());
    p.title="Back";CHECK(!p.showCard());p.card=ProjectInfo::Card::Always;CHECK(p.showCard());
    std::cout<<"Project Info: legacy bytes, grouped notes, Unicode, covers, opt-out and invalid input pass.\n";
}
