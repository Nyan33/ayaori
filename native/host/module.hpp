// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ayplug.h"
#include "digest.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace ay {
namespace fs=std::filesystem;
inline void check(bool valid,const char* text) {
    if (!valid) throw std::runtime_error(text);
}
#if defined(__ANDROID__) && defined(__aarch64__)
inline constexpr auto target="android-arm64", suffix=".so";
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
inline constexpr auto target="windows-x86_64", suffix=".dll";
#elif defined(__linux__) && defined(__x86_64__)
inline constexpr auto target="linux-x86_64", suffix=".so";
#elif defined(__linux__) && defined(__aarch64__)
inline constexpr auto target="linux-arm64", suffix=".so";
#else
#error "Unsupported target for the native plug-in experiment"
#endif

inline std::vector<uint8_t> readBounded(const fs::path& path, size_t limit) {
    check(!fs::is_symlink(path) && fs::is_regular_file(path), "expected regular file");
    auto size=fs::file_size(path);
    check(size>0 && size<=limit, "empty or oversized file");
    std::vector<uint8_t> data(size);
    std::ifstream input(path,std::ios::binary);
    check(bool(input.read(reinterpret_cast<char*>(data.data()),std::streamsize(size))) &&
          input.peek()==std::char_traits<char>::eof(),"read failed");
    return data;
}

inline void validate(const AyApi* api, const std::string& id) {
    check(api && api->abi==1 && api->size==sizeof(AyApi) && api->id && api->id==id &&
          api->name && api->lanes && api->params && api->create && api->destroy &&
          api->reset && api->render && api->get && api->set && api->patch &&
          api->sample && api->save && api->load,"ABI mismatch");
    check(api->lane_count && api->lane_count<=AY_MAX_LANES && api->param_count &&
          api->param_count<=AY_MAX_PARAMS && api->patch_count<=256 &&
          (!api->patch_count || api->patches) && api->max_sample_bytes<=65536,"bad counts");
    const auto mask=(1u<<api->lane_count)-1;
    for(uint32_t i=0;i<api->lane_count;i++)
        check(api->lanes[i].name && !api->lanes[i].reserved,"invalid lane");
    for(uint32_t i=0;i<api->param_count;i++){
        auto& p=api->params[i];
        check(p.id && !(p.lanes & ~mask) && p.name && p.group && std::isfinite(p.minimum) &&
              std::isfinite(p.maximum) && p.minimum<=p.initial && p.initial<=p.maximum,"invalid parameter");
        for(uint32_t j=0;j<i;j++) check(api->params[j].id!=p.id,"duplicate parameter ID");
    }
    for(uint32_t i=0;i<api->patch_count;i++){
        auto& p=api->patches[i];
        check(p.id && p.lanes && !(p.lanes & ~mask) && p.name,"invalid patch");
        for(uint32_t j=0;j<i;j++) check(api->patches[j].id!=p.id,"duplicate patch ID");
    }
}

// Never take a path or a trust pin from a song, manifest, or a search path.
// This is an in-process host for immutable, locally built first-party modules.
class Module {
#ifdef _WIN32
    HMODULE handle{};
    void close() { if (handle) FreeLibrary(handle); }
#else
    void* handle{};
    void close() { if (handle) dlclose(handle); }
#endif
public:
    fs::path path;
    const AyApi* api{};
    Module(const Module&)=delete;
    Module& operator=(const Module&)=delete;
    Module(const fs::path& supplied,std::string_view sha) {
        check(sha.size()==64,"trusted SHA-256 required");
        check(supplied.is_absolute() && !fs::is_symlink(supplied) &&
              supplied==fs::canonical(supplied) && supplied.extension()==".ayplug","use an absolute local package");
        path=supplied;
        auto name=path.stem().string();
        check(name=="Nessie" || name=="Ginny"
#ifdef AY_TEST_MODULE
              || name=="Fixture"
#endif
              ,"unknown instrument");
        std::string id="org.ayaori.";
        for(char c:name) id+=char((c>='A' && c<='Z') ? c-'A'+'a' : c);
        const auto file=name+suffix;
        auto manifest=readBounded(path/"manifest.json",1024);
        std::string expected="{\"format\":\"ayplug\",\"abi\":1,\"id\":\""+id+
            "\",\"target\":\""+target+"\",\"module\":\""+file+"\",\"sha256\":\""+std::string(sha)+"\"}\n";
        check(std::equal(manifest.begin(),manifest.end(),expected.begin(),expected.end()),"manifest or pin mismatch");
        auto lib=path/file;
        check(digest(readBounded(lib,32*1024*1024))==sha,"binary digest mismatch");
#ifdef _WIN32
        handle=LoadLibraryExW(lib.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto entry=handle?reinterpret_cast<AyEntry>(GetProcAddress(handle,"ayaori_plugin")):nullptr;
#else
        handle=dlopen(lib.c_str(),RTLD_NOW|RTLD_LOCAL);
        auto entry=handle?reinterpret_cast<AyEntry>(dlsym(handle,"ayaori_plugin")):nullptr;
#endif
        try {
            check(entry && !entry(0) && !entry(2),"missing entry or version rejection");
            api=entry(AY_ABI_VERSION);
            validate(api,id);
        } catch(...) { close(); throw; }
    }
    ~Module(){close();}
};

struct Instance {
    const AyApi& api;
    void* data;
    Instance(const Module& m,uint32_t rate):api(*m.api),data(api.create(rate)) {
        check(data!=nullptr,"instance creation failed");
    }
    Instance(const Instance&)=delete;
    Instance& operator=(const Instance&)=delete;
    ~Instance(){api.destroy(data);}
    std::vector<uint8_t> save() const {
        uint32_t n=api.save(data,nullptr,0);
        check(n && n<=AY_MAX_STATE,"state size");
        std::vector<uint8_t> out(n);
        check(api.save(data,out.data(),n)==n,"save failed");
        return out;
    }
};
}
