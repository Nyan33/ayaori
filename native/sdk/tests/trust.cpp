// SPDX-License-Identifier: GPL-3.0-only
#include "host.hpp"
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>
using namespace ayaori::sdk;
static void check(bool valid,const char* why){if(!valid)throw std::runtime_error(why);}
static void rejects(const TrustedBuild& grant,std::string_view why) {
    try{Module m(grant);}
    catch(const std::runtime_error& e){if(e.what()==why)return;throw;}
    throw std::runtime_error("accepted untrusted build");
}
int main(int argc,char** argv) try {
    check(argc==4,"pass two local packages and scratch");
    const auto temp=fs::absolute(argv[3])/("trust-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directories(temp),"new test directory required");
    for(int i=1;i<=2;++i) {
        fs::path path=fs::canonical(argv[i]);
        std::string pin;std::ifstream(path.parent_path()/(path.filename().string()+".sha256"))>>pin;
        rejects({path,{}},"an independent trusted SHA-256 is required");
        auto wrong=pin;wrong[0]=pin.at(0)=='1'?'2':'1';
        rejects({path,wrong},"metadata differs from trusted pin");
        rejects({path.filename(),pin},"unsafe-path");
        Module good({path,pin});Instance use(good,44100);
        const auto& meta=good.metadata();
        check(meta.abi==2 && (i==1?meta.role=="instrument":meta.role=="effect"),"role");
        for(uint32_t j=0;j<good.api().parameter_count;j++){
            const auto& p=good.api().parameters[j];
            check(use.get(p.id)==p.initial,"default mismatch");
        }
        const auto copy=temp/path.filename();
        fs::copy(path,copy,fs::copy_options::recursive);
        const auto file=copy/meta.module;
        std::ofstream(file,std::ios::binary|std::ios::app).put('x');
        rejects({copy,pin},"binary differs from trusted pin");
        fs::copy_file(path/meta.module,file,fs::copy_options::overwrite_existing);
        auto manifest=copy/"manifest.json";
        std::ifstream in(manifest,std::ios::binary);std::string json{std::istreambuf_iterator<char>(in),{}};in.close();
        json.replace(json.find("1.0.0"),5,"2.0.0");
        std::ofstream(manifest,std::ios::binary|std::ios::trunc)<<json;
        rejects({copy,pin},"manifest mismatch");
        std::cout<<meta.name<<": trusted pin accepted; absent/wrong pin, modified file and false descriptor rejected\n";
    }
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
