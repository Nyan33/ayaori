// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "control_codec.hpp"
#include "project_storage.hpp"

namespace ayaori {
inline void writeStorage(std::ostream& out,const ProjectStorage& data){
    if(!data.valid() || !data.folder)throw std::runtime_error("Invalid project folder");
    out<<"{\"version\":1,\"id\":\""<<data.id<<"\",\"backup\":"<<int(data.backup)
       <<",\"collect\":"<<int(data.collect)<<'}';
}
inline ProjectStorage readStorage(std::string_view& in){
    controlWire::Reader r{in,"Invalid project folder"};
    r.token("{\"version\":1,\"id\":\"");
    r.require(r.text.size()>=32);
    ProjectStorage result;
    result.folder=true;
    result.id=r.text.substr(0,32);r.text.remove_prefix(32);
    r.require(result.valid());
    const auto flag=[&]{int n=r.number();r.require(n<2);return bool(n);};
    r.token("\",\"backup\":");result.backup=flag();
    r.token(",\"collect\":");result.collect=flag();
    r.token("}");in=r.text;
    return result;
}
}
