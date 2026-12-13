// SPDX-License-Identifier: GPL-3.0-only
#include "module.hpp"
#include <iostream>
using namespace ay;
template<class F> void reject(F attempt) {
    try { attempt(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("negative test unexpectedly succeeded");
}
int main(int argc,char** argv) try {
    check(argc==2,"pass build directory");
    check(digest({})=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","empty");
    const std::string abc="abc";
    check(digest({reinterpret_cast<const uint8_t*>(abc.data()),abc.size()})==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","abc");
    const auto root=fs::canonical(argv[1]);
    const auto path=root/"Fixture.ayplug";
    std::string pin;
    std::ifstream(root/"Fixture.ayplug.sha256")>>pin;
    Module ok(path,pin);
    Instance instance(ok,48000);
    float samples[2]{};
    check(ok.api->render(instance.data,samples,1,nullptr,0)==AY_OK && samples[1]==0.125f,"entry");
    reject([&]{Module m(path,"");});
    reject([&]{Module m(path,std::string(64,'a'));});
    reject([&]{Module m("Fixture.ayplug",pin);});
    reject([&]{Module m(path/".."/"Fixture.ayplug",pin);});
    reject([&]{validate(nullptr,"org.ayaori.fixture");});
    auto bad=*ok.api;
    bad.render=nullptr;
    reject([&]{validate(&bad,"org.ayaori.fixture");});
    bad=*ok.api;bad.abi=2;
    reject([&]{validate(&bad,"org.ayaori.fixture");});
    bad=*ok.api;bad.size--;
    reject([&]{validate(&bad,"org.ayaori.fixture");});
    bad=*ok.api;bad.lane_count=AY_MAX_LANES+1;
    reject([&]{validate(&bad,"org.ayaori.fixture");});
    bad=*ok.api;
    AyParam params[2]={bad.params[0],bad.params[0]};
    bad.params=params;bad.param_count=2;
    reject([&]{validate(&bad,"org.ayaori.fixture");});
    const auto temp=root/"bad"/"Fixture.ayplug";
    fs::create_directories(temp);
    const auto manifest=temp/"manifest.json", lib=temp/("Fixture"+std::string(suffix));
    fs::copy_file(path/lib.filename(),lib,fs::copy_options::overwrite_existing);
    std::ofstream(manifest)<<"{}";
    reject([&]{Module m(temp,pin);});
    fs::copy_file(path/"manifest.json",manifest,fs::copy_options::overwrite_existing);
    std::ofstream(lib,std::ios::binary|std::ios::app)<<"tampered";
    reject([&]{Module m(temp,pin);});
    std::cout<<"SHA-256 vectors, live DSO and 12 rejection cases passed\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
