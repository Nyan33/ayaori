// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "control_codec.hpp"
#include "project_info.hpp"

namespace ayaori {
// Same canonical lower-case hex as the existing v17 reader. Optional fields
// have fixed positions, so no user string is ever interpreted as a JSON key.
inline void writeProjectInfo(std::ostream& out,const ProjectInfo& info){
    out<<"{\"version\":1,\"card\":"<<int(info.card)<<",\"tags\":[";
    bool first=true;
    for(auto field:ProjectInfo::fields){
        if(!first)out<<',';
        controlWire::label(out,info.*field);
        first=false;
    }
    out<<"],\"numbers\":["<<info.track<<','<<info.tracks<<','<<info.disc<<','<<info.discs
       <<"],\"notes\":";
    controlWire::label(out,info.notes);
    out<<",\"png\":";
    controlWire::label(out,info.cover.png());
    out<<'}';
}
inline ProjectInfo readProjectInfo(std::string_view& in){
    ProjectInfo info;
    controlWire::Reader r{in,"Invalid Project Info"};
    r.token("{\"version\":1,\"card\":");
    int mode=r.number();
    r.require(mode<=int(ProjectInfo::Card::Never));info.card=ProjectInfo::Card(mode);
    r.token(",\"tags\":[");
    bool first=true;
    for(auto field:ProjectInfo::fields){
        if(!first)r.token(",");
        info.*field=r.bytes(ProjectInfo::MaxField);
        first=false;
    }
    r.token("],\"numbers\":[");
    info.track=r.number();r.token(",");info.tracks=r.number();r.token(",");
    info.disc=r.number();r.token(",");info.discs=r.number();
    r.token("],\"notes\":");info.notes=r.bytes(ProjectInfo::MaxNotes);
    r.token(",\"png\":");auto png=r.bytes(CoverArt::MaxBytes);
    if(!png.empty())info.cover=CoverArt(std::move(png));
    r.token("}");r.require(!info.empty() && info.valid());
    in=r.text;
    return info;
}
}
