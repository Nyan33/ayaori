// SPDX-License-Identifier: GPL-3.0-only
#include "check.hpp"
#include "media.hpp"
#include "../host/digest.hpp"
#include <chrono>
using namespace tests;
namespace {
void exercise(const fs::path& root,Module& m) {
    check(ay::digest({})=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","empty digest");
    check(ay::digest(State(1000000,'a'))=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0","million a");
    check(ay::digest(State(56,'a'))=="b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a","SHA boundary");
    constexpr size_t length=AY_MAX_STATE*4;
    auto input=root/"source.raw",bad=root/"bad.raw",other=root/"other.raw";
    std::ofstream(input,std::ios::binary)<<"PCM"<<std::string(length-3,'@');
    std::ofstream(bad,std::ios::binary)<<"bad!";
    std::ofstream(other,std::ios::binary)<<"PCM!";
    MediaStore store(root,length+8);
    auto a=store.import_file(input).get();
    check(a->bytes().size()==length && a->key().size()==64,"bank size");
    const auto k=a->key();auto persisted=root/"media"/(k+".bin");
    check(store.import_file(input).get()->key()==k,"duplicate should not consume quota");
    auto wrong=store.import_file(other).get();
    auto invalid=store.import_file(bad).get();
    reject([&]{store.open("../escape").get();});
    reject([&]{store.open(std::string(64,'f')).get();});
    std::ofstream(other,std::ios::binary)<<"PCM!!!!";
    reject([&]{store.import_file(other).get();});
    auto big=root/"big.raw";
    std::ofstream(big,std::ios::binary).put('x');
    fs::resize_file(big,AY_MAX_MEDIA_V2+1ull);
    {MediaStore cap(root);reject([&]{cap.import_file(big).get();});}
    fs::remove(big);
    Instance sample(m,48000);
    check(sample.bind(a),"valid bank rejected");a.reset();
    auto state=sample.save();check(state.size()==32,"state grew with media");
    check(!sample.bind(invalid) && sample.save()==state,"bad bind lost the good bank");
    float out[4]{};AyBlockV2 block{sizeof(block),2,0,nullptr,out,nullptr,0,0};
    check(sample.process(block)==AY_OK && out[3]==.25f,"bank memory was not retained");
    Instance restored(m,44100);
    check(!restored.load(state) && restored.bind(wrong) && !restored.load(state),"accepted foreign key");
    fs::remove(input);
    check(restored.bind(store.open(k).get()) && restored.load(state),"project failed after source removed");
    check(restored.process(block)==AY_OK && out[0]==.25f,"reopened output wrong");
    check(restored.bind({}) && restored.process(block)==AY_OK && !out[0],"detach failed");
    std::fstream(persisted,std::ios::binary|std::ios::in|std::ios::out).put('X');
    reject([&]{store.open(k).get();});
    check(sample.process(block)==AY_OK && out[0]==.25f,"active immutable data changed");
#ifndef _WIN32
    fs::remove(persisted);fs::create_symlink(other,persisted);
    reject([&]{store.open(k).get();});
#endif
    std::cout<<"Async bank: 524288 B with 32 B state. Imported, deduplicated, rebound; rejected wrong digest, quota, oversized and invalid data\n";
}
}
int main(int argc,char** argv) try {
    check(argc==3,"pass Bank package and scratch");
    Module m(trusted(argv[1]));auto root=fs::absolute(argv[2])/("media-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(fs::create_directories(root),"new scratch required");exercise(fs::canonical(root),m);return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
