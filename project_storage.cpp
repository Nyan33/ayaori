// SPDX-License-Identifier: GPL-3.0-only
#include "project_storage.hpp"
#include "engine.hpp"
#include "src/devices/digest.hpp"
#include "src/devices/factory_bank.hpp"
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace ayaori::storage {
namespace fs=std::filesystem;
using Font=devices::SoundFont;
namespace {
void require(bool ok,const char* why){
    if(!ok)throw std::runtime_error(why);
}
bool safe(const Path& path,bool directory)try{
    if(!path.is_absolute() || path.lexically_normal()!=path)return false;
    const auto text=path.generic_u8string();
    if(text.empty() || text.starts_with(u8"//") || text.starts_with(u8"\\") ||
       text.find(char8_t{})!=text.npos || path.relative_path().generic_u8string().find(u8':')!=text.npos)return false;
#ifdef _WIN32
    if(path.native().starts_with(L"\\\\") || path.root_name().native().size()!=2 ||
       GetDriveTypeW(path.root_path().c_str())==DRIVE_REMOTE)return false;
#endif
    Path node=path.root_path();
    for(const auto& leaf:path.relative_path()){
        if(leaf=="." || leaf==".." || leaf.empty())return false;
        node/=leaf;
        if(fs::is_symlink(fs::symlink_status(node)))return false;
#ifdef _WIN32
        if(GetFileAttributesW(node.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)return false;
#endif
    }
    return (directory?fs::is_directory(path):fs::is_regular_file(path)) && fs::canonical(path)==path;
}catch(...){return false;}
Path asPath(const std::string& utf8){
    return Path(std::u8string(utf8.begin(),utf8.end()));
}
bool digest(std::string_view value){
    return value.size()==64 && value.find_first_not_of("0123456789abcdef")==value.npos;
}
void ensureFolder(const Path& path){
    require(checkedRoot(path.parent_path()),"Choose a local project folder without symbolic links");
    if(fs::symlink_status(path).type()==fs::file_type::not_found)fs::create_directory(path);
    require(checkedRoot(path),"Project media folder is linked or unavailable");
}
bool sameFile(const Path& path,const std::string& id,bool sf2){
    if(!approvedFile(path,sf2))return false;
    if(sf2)return Font::load(path)->digest()==id;
    return readSourceWav(path)->source.sha256==id;
}
// Only append immutable content-addressed assets. A pre-existing file is
// never replaced, even if it is corrupt. The manifest is committed last.
void publish(const Path& dst,std::span<const uint8_t> bytes,const std::string& id,bool sf2){
    require(devices::sha256(bytes)==id,"Source changed. Relink the original before collecting.");
    ensureFolder(dst.parent_path());
    if(fs::symlink_status(dst).type()!=fs::file_type::not_found){
        require(sameFile(dst,id,sf2),"A project media file has changed. Its original has not been overwritten.");
        return;
    }
#ifdef _WIN32
    auto* handle=_wfopen(dst.c_str(),L"wbx");
#else
    auto* handle=std::fopen(dst.c_str(),"wbx");
#endif
    require(handle!=nullptr,"Cannot create a project media file");
    const auto written=std::fwrite(bytes.data(),1,bytes.size(),handle);
    if(std::fclose(handle)!=0 || written!=bytes.size()){
        std::error_code ec;
        fs::remove(dst,ec);
        throw std::runtime_error("Cannot finish writing project media");
    }
}
Path approvedPath(const Paths& links,const std::string& id,bool sf2){
    for(const auto& [key,file]:links)if(id==key && approvedFile(file,sf2))return file;
    return {};
}
}

bool checkedRoot(const Path& path){return safe(path,true);}
bool approvedFile(const Path& path,bool sf2)try{
    auto ext=path.extension().string();
    for(auto& c:ext)if(c>='A'&&c<='Z')c=char(c+32);
    if(ext!=(sf2?".sf2":".wav") || !safe(path,false))return false;
    const auto n=fs::file_size(path);
    return n>=12 && n<=(sf2?Font::MaxFileBytes:16*1024*1024u);
}catch(...){return false;}
Path localFile(const Path& project,std::string_view id,bool sf2){
    require(digest(id),"Invalid media identifier");
    return fs::absolute(project).parent_path()/(sf2?"SoundFonts":"Audio")/
           (std::string(id)+(sf2?".sf2":".wav"));
}
void resolve(Song& song,const Path& project,const Paths& approved){
    if(!song.storage.folder || project.empty())return;
    std::map<const Sample*,SamplePtr> waves;
    recordings(song,[&](SamplePtr& take){
        if(!take->source.missing)return;
        const auto id=take->source.sha256;
        auto [it,first]=waves.try_emplace(take.get());
        if(first)try{
            const auto local=localFile(project,id,false);
            const bool managed=approvedFile(local,false);
            const auto path=managed?local:approvedPath(approved,take->source.identity,false);
            if(!path.empty()){
                auto data=std::const_pointer_cast<Sample>(readSourceWav(path));
                if(data->source.sha256==id){
                    data->source.managed=managed;
                    data->source.label=take->source.path;
                    data->source.identity=take->source.identity;
                    it->second=std::move(data);
                }
            }
        }catch(const std::exception&){/* missing: keep the original timing */}
        const auto& data=it->second;
        if(data && take->rate==data->rate && take->channels==data->channels && take->frames()==data->frames())take=data;
    });
    std::map<std::string,Font::Ptr> fonts;
    uint64_t remaining=512ull*1024*1024;
    for(auto& instrument:song.rack.instruments){
        if(!instrument.font || !instrument.font->missing())continue;
        const auto id=instrument.font->digest();
        auto [it,first]=fonts.try_emplace(id);
        if(first)try{
            const auto local=localFile(project,id,true);
            const auto path=approvedFile(local,true)?local:approvedPath(approved,id,true);
            if(!path.empty() && fs::file_size(path)<=remaining){
                auto font=Font::load(path);
                if(font->digest()==id){remaining-=font->bytes().size();it->second=std::move(font);}
            }
        }catch(const std::exception&){/* preserve bank/program for a later relink */}
        const auto& font=it->second;
        if(font && font->find(instrument.bank,instrument.program))instrument.font=font;
    }
}
// Reuse a previously gathered WAV after Save As or Undo, even with Copy off.
static Path retainedWave(const Path& previous,std::string_view id){
    if(previous.empty())return {};
    const auto prior=localFile(previous,id,false);
    if(approvedFile(prior,false))return prior;
    const auto removed=prior.parent_path().parent_path()/"Recovery"/prior.filename();
    if(approvedFile(removed,false)){
        try{if(sameFile(removed,std::string(id),false))return removed;}
        catch(const std::exception&){/* an unrelated file in Recovery is not a source */}
    }
    return {};
}
void collect(const Song& song,const Path& project,const Path& previous){
    // Several recordings can have distinct provenance and the same bytes.
    // Losing just the first original must not strand the other recordings.
    struct Group {bool managed=false;std::set<Path> sources;};
    std::map<std::string,Group> waves;
    recordings(song,[&](const SamplePtr& take){
        const auto& source=take->source;
        if(source.sha256.empty() || source.missing)return;
        auto& group=waves[source.sha256];
        group.managed|=source.managed;
        if(!source.path.empty())group.sources.insert(asPath(source.path));
    });
    for(const auto& [id,group]:waves){
        const auto prior=retainedWave(previous,id);
        if(!song.storage.collect && !group.managed && prior.empty())continue;
        const auto dst=localFile(project,id,false);
        if(sameFile(dst,id,false))continue;
        const auto copy=[&](const Path& source){
            if(!approvedFile(source,false))return false;
            std::error_code ec;
            const auto size=fs::file_size(source,ec);
            if(ec || size>16*1024*1024)return false;
            std::vector<uint8_t> bytes(static_cast<size_t>(size));
            std::ifstream input(source,std::ios::binary);
            if(!input.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(size)) ||
               input.peek()!=std::char_traits<char>::eof() || devices::sha256(bytes)!=id)return false;
            publish(dst,bytes,id,false);
            return true;
        };
        if(!prior.empty() && copy(prior))continue;
        require(std::any_of(group.sources.begin(),group.sources.end(),copy),
                "The original WAV is unavailable or changed. Relink it or leave it linked.");
    }
    std::set<std::string> seen;
    static const std::string factory=devices::sha256(devices::factoryBank());
    for(const auto& instrument:song.rack.instruments){
        const auto& font=instrument.font;
        if(!font || font->missing() || font->digest()==factory || !seen.insert(font->digest()).second)continue;
        const auto& src=font->sourcePath();
        const auto dst=localFile(project,font->digest(),true);
        if(!song.storage.collect && !src.empty() && src.filename()!=dst.filename() &&
           (previous.empty() || !approvedFile(localFile(previous,font->digest(),true),true)))continue;
        if(!sameFile(dst,font->digest(),true))publish(dst,font->bytes(),font->digest(),true);
    }
}
}
