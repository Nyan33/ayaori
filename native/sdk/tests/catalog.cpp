// SPDX-License-Identifier: GPL-3.0-only
#include "catalog.hpp"
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>
using namespace ayaori::sdk;
namespace {
void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
std::string read(const fs::path& path) {
    std::ifstream in(path,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};
}
void write(const fs::path& path,std::string_view text) {
    std::ofstream out(path,std::ios::binary);out<<text;out.close();require(bool(out),"write failed");
}
std::string sub(std::string s,std::string_view from,std::string_view to) {
    auto at=s.find(from);require(at!=s.npos,"bad test");s.replace(at,from.size(),to);return s;
}
}
int main(int argc,char** argv) try {
    require(argc==3,"pass fixtures and new test scratch");
    fs::path fixtures=argv[1],root=fs::absolute(argv[2]);
    fs::create_directories(root);
    root=fs::canonical(root)/("catalog-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    require(fs::create_directory(root),"need fresh scratch");
    auto reed=read(fixtures/"Reed.json"),trim=read(fixtures/"Trim.json");
    const auto target="linux-x86_64";
    auto check=[&](const std::string& sample, Status expected=Status::malformed) {
        auto r=parse(sample,target);
        if(r.status!=expected)throw std::runtime_error("parse mismatch: "+std::string(reason(r.status)));
    };
    check(reed,Status::ok);check(trim,Status::ok);
    check(sub(reed,"\"Reed\"","\"Reed \\ud83c\\udfb5\""),Status::ok);
    auto utf=parse(sub(reed,"\"Reed\"","\"Кларнет\""),target);
    require(utf.meta.name=="Кларнет","UTF-8");
    check(sub(reed,"\"Reed\"","\"\\ud800\""));
    check(sub(reed,"\"Reed\"","\"\\u0000\""));
    check(sub(reed,"\"Reed\"","\"\xc0\x88\""));
    check(sub(reed,"\"Reed\"","\"\\u202e\""));
    check(sub(reed,"\"Reed\"","\"    \""));
    check(sub(reed,"\"abi\":2","\"abi\":0"),Status::unsupported_abi);
    check(sub(reed,"\"abi\":2","\"abi\":3"),Status::unsupported_abi);
    check(sub(reed,"\"abi\":2","\"abi\":02"));
    check(sub(reed,"\"abi\":2","\"abi\":2,\"abi\":2"));
    check(sub(reed,"\"abi\":2","\"abi\":2,\"\\u0061bi\":2"));
    check(sub(reed,"\"abi\":2","\"abi\":2,\"plugin\":\"ignore\""));
    check(sub(reed,"\"abi\":2","\"abi\":\"2\""));
    check(sub(reed,"\"abi\":2","\"abi\":4294967296"));
    check(sub(reed,"\"abi\":2","\"abi\":[]"));
    check(sub(reed,"\"abi\":2","\"abi\":{}"));
    check(sub(reed,"\"abi\":2","\"abi\":2.0"));
    check(sub(reed,"\"midi\":true","\"midi\":1"));
    check(sub(reed,"\"midi\":true","\"midi\":true,"));
    check(sub(reed,"\"inputs\":0","\"inputs\":2"));
    check(sub(trim,"\"inputs\":2","\"inputs\":0"));
    check(sub(trim,"\"outputs\":2","\"outputs\":1"));
    check(sub(trim,"\"effect\"","\"instrument\""));
    check(sub(reed,"org.ayaori.reed","org..reed"));
    check(sub(reed,"org.ayaori.reed","org.ayaori.unknown-"));
    check(sub(reed,"1.0.0","1.0.0-rc"));
    check(sub(reed,"1.0.0","1.0.01"));
    check(sub(reed,"1.0.0","65536.0.1"));
    check(sub(reed,"0123456789abcdef","0123456789ABCDEF"));
    for(auto leaf:{"../Reed.so","\\u002e./Reed.so","/foo.so","C:/test.so","Reed.dll","a\\\\b.so","a.so.so"})
        check(sub(reed,"Reed.so",leaf));
    check(sub(reed,"linux-x86_64","linux-arm64"),Status::unsupported_target);
    auto win=sub(sub(trim,target,"windows-x86_64"),"Trim.so","Trim.dll");
    require(parse(win,"windows-x86_64").status==Status::ok,"Windows metadata");
    require(parse(sub(trim,target,"android-arm64"),"android-arm64").status==Status::ok,"Android metadata");
    for(std::size_t n=0;n<reed.find_last_of('}')+1;n++)check(reed.substr(0,n));
    check(reed+"{}");check(reed+std::string(4096,' '),Status::oversize);
    auto legacy=std::string(R"({"format":"ayplug","abi":1,"id":"org.ayaori.nessie","target":"linux-x86_64","module":"Nessie.so","sha256":")")+
        std::string(64,'a')+"\"}";
    check(legacy,Status::legacy);
    check(sub(legacy,"org.ayaori.nessie","org.ayaori.ginny"));
    const auto dir=root/"Reed.ayplug";
    fs::create_directory(dir);
    require(inspect(dir,target).status==Status::missing_manifest,"missing manifest");
    write(dir/"manifest.json",reed);
    require(inspect(dir,target).status==Status::missing_module,"missing module");
    write(dir/"Reed.so","this is deliberately not a loadable module");
    require(catalog(root,target).at(0).status==Status::ok,"scanner must not require load or digest");
    auto other=root/"Other.ayplug";fs::create_directory(other);
    write(other/"manifest.json",sub(reed,"Reed.so","Other.so"));write(other/"Other.so","a");
    auto cat=catalog(root,target);
    require(cat.size()==2 && cat[0].status==Status::duplicate && cat[1].status==Status::duplicate,"duplicate IDs");
    write(other/"manifest.json",reed);require(inspect(other,target).status==Status::bad_path,"stem mismatch");
    write(other/"manifest.json",std::string(4097,' '));require(inspect(other,target).status==Status::oversize,"file limit");
#ifndef _WIN32
    fs::remove(other/"manifest.json");fs::create_symlink(dir/"manifest.json",other/"manifest.json");
    require(inspect(other,target).status==Status::bad_path,"manifest symlink");
    fs::remove(dir/"Reed.so");fs::create_symlink(other/"Other.so",dir/"Reed.so");
    require(inspect(dir,target).status==Status::bad_path,"binary symlink");
#endif
    std::cout<<"Static metadata: ABI 1 + 2, four targets, UTF-8, strict bounds, duplicates and no binary execution passed\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
