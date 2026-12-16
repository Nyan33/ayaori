// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace ayaori {
// The chosen parent and the user's approved external file paths never go
// into the document. Each Save As creates an independent local namespace.
struct ProjectStorage {
    bool folder=false;
    bool backup=true;
    bool collect=true;
    std::string id;
    bool valid() const noexcept {
        return folder ? id.size()==32 && id.find_first_not_of("0123456789abcdef")==id.npos : id.empty();
    }
    bool operator==(const ProjectStorage&) const=default;
};

struct Song;
namespace storage {
template<class Session,class Fn>
void recordings(Session& song,Fn visit){
    for(auto& row:song.tracks){
        if(row.sample.data)visit(row.sample.data);
        for(auto& layer:row.extraAudio)if(layer.data)visit(layer.data);
    }
    if constexpr(requires {song.retainedAudio;})
        for(auto& entry:song.retainedAudio)if(entry.data)visit(entry.data);
}
using Path=std::filesystem::path;
using Paths=std::vector<std::pair<std::string,Path>>;
// Relative media names can only be derived from a checked digest and a
// fixed file type. A serialized display label is never a path capability.
Path localFile(const Path& project,std::string_view digest,bool soundFont);
bool approvedFile(const Path& path,bool soundFont);
bool checkedRoot(const Path&);
void resolve(Song&,const Path& project,const Paths& approved={});
void collect(const Song&,const Path& project,const Path& previous={});
}
}
