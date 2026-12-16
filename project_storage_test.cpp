// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "src/devices/factory_bank.hpp"
#include "src/devices/tests/check.hpp"
#include <chrono>
#include <fstream>
#include <iostream>

using namespace ayaori;
namespace fs=std::filesystem;
static std::string read(const fs::path& path){
    std::ifstream in(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
static void write(const fs::path& path,const auto& bytes){
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    out.close();CHECK(out.good());
}
static std::vector<uint8_t> wave(){
    std::vector<uint8_t> b;
    auto tag=[&](std::string t){b.insert(b.end(),t.begin(),t.end());};
    auto put=[&](int n,int size=4){while(size--){b.push_back(uint8_t(n));n>>=8;}};
    tag("RIFF");put(36+4800);tag("WAVE");tag("fmt ");put(16);
    put(1,2);put(1,2);put(48000);put(144000);put(3,2);put(24,2);
    tag("data");put(4800);
    for(int i=0;i<1600;++i)put(i*1901,3);
    return b;
}
int main(){
    const auto root=fs::canonical(fs::temp_directory_path())/
        ("ayaori-storage-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(root));
    auto source=root/"test.wav",other=root/"other.wav",sf=root/"font.sf2";
    auto folder=root/"First",linked=root/"Linked";
    CHECK(fs::create_directory(folder) && fs::create_directory(linked));
    const auto project=folder/"First.ayaori",link=linked/"Linked.ayaori";
    auto raw=wave();write(source,raw);write(other,raw);
    auto bank=devices::factoryBank();
    const std::string title="Thread Studies";
    auto where=std::search(bank.begin(),bank.end(),title.begin(),title.end());
    CHECK(where!=bank.end());*where='L';write(sf,bank);
    auto font=devices::SoundFont::load(sf);
    auto s=Song::blank();
    for(int i=0;i<4;++i)CHECK(s.activate(i));
    s.tracks[0].sample={readSourceWav(source),60,10,1200,AudioRegion{}};
    s.tracks[0].sample.region->tick=PPQ;
    s.tracks[0].sample.region->fit=AudioFit::Beats;
    s.tracks[0].sample.region->amount=PPQ*8;
    s.tracks[1].sample=s.tracks[0].sample.sampler();
    s.tracks[2].sample={readSourceWav(other),60};
    int schema=0;
    const auto prior=encode(s);
    CHECK(decode(prior,&schema)==s && schema==17 && prior.find("projectStorage")==std::string::npos);
    const auto& preset=font->presets().back();
    s.rack.instruments[3]={true,font,preset.bank,preset.program};
    s.storage={true,false,true,std::string(32,'a')};
    CHECK(s.valid());
    saveSong(s,project);
    const auto data=read(project);
    CHECK(data.find(root.string())==std::string::npos && data.find("projectStorage")!=std::string::npos);
    const auto& original=s.tracks[0].sample.data->source;
    const auto& alternate=s.tracks[2].sample.data->source;
    CHECK(original.identity!=alternate.identity && original.sha256==alternate.sha256);
    const auto wav=storage::localFile(project,original.sha256,false),
               gathered=storage::localFile(project,font->digest(),true);
    CHECK(read(wav)==read(source) && read(gathered)==read(sf));
    CHECK(std::distance(fs::directory_iterator(folder/"Audio"),fs::directory_iterator())==1);
    auto restored=std::make_unique<Song>(readSong(project,&schema));
    CHECK(schema==17 && *restored==s && encode(*restored)==data);
    CHECK(restored->tracks[0].sample.data==restored->tracks[1].sample.data);
    CHECK(restored->tracks[0].sample.data!=restored->tracks[2].sample.data);
    const auto offline=std::make_unique<Song>(decode(data));
    CHECK(offline->tracks[0].sample.data->source.missing && offline->rack.instruments[3].font->missing());
    CHECK(encode(*offline)==data);
    fs::rename(wav,wav.string()+".old");
    fs::rename(gathered,gathered.string()+".old");
    *restored=readSong(project);
    CHECK(restored->valid() && restored->tracks[0].sample.data->source.missing &&
          restored->tracks[0].sample.region==s.tracks[0].sample.region);
    CHECK(restored->rack.instruments[3].font->missing() && restored->rack.instruments[3].program==preset.program);
    CHECK(restored->tracks[0].sample.data->at(42,0)==0);
    saveSong(*restored,project);CHECK(read(project)==data);
    write(wav,std::string("private unrelated file"));reject([&]{saveSong(s,project);});
    CHECK(read(project)==data && read(wav)=="private unrelated file");fs::remove(wav);
#ifndef _WIN32
    fs::create_symlink(source,wav);
    CHECK(readSong(project).tracks[0].sample.data->source.missing);
    reject([&]{saveSong(s,project);});fs::remove(wav);
    fs::create_directory_symlink(folder,linked/"Audio");
    reject([&]{saveSong(s,link);});fs::remove(linked/"Audio");
#endif
    s.storage.collect=false;saveSong(s,link);
    CHECK(!fs::exists(linked/"Audio") && !fs::exists(linked/"SoundFonts"));
    *restored=readSong(link);
    CHECK(restored->tracks[0].sample.data->source.missing);
    storage::resolve(*restored,link,{{original.identity,source},{font->digest(),sf}});
    CHECK(!restored->tracks[0].sample.data->source.missing && restored->tracks[2].sample.data->source.missing);
    storage::resolve(*restored,link,{{alternate.identity,other}});
    CHECK(*restored==s);
    saveWorkerSnapshot(*restored,root/"worker.ayaori");
    CHECK(readSong(root/"worker.ayaori").tracks[0].sample==s.tracks[0].sample);
    saveWorkerSnapshot(*offline,root/"offline.ayaori");
    CHECK(readSong(root/"offline.ayaori").rack.instruments[3].font->missing());
    auto malformed=data;
    malformed[malformed.find(original.sha256)]='/';reject([&]{(void)decode(malformed);});
    malformed=data;malformed.replace(malformed.find(":1600:"),6,":999999999:");
    reject([&]{(void)decode(malformed);});
    malformed=data;malformed[malformed.find(std::string(32,'a'))]='.';reject([&]{(void)decode(malformed);});
    // Two identities share the same content. Only the second still exists;
    // collect exactly one verified copy and preserve both identities.
    const auto alias=root/"Alias";
    CHECK(fs::create_directory(alias));
    const auto shared=alias/"Both.ayaori";
    auto both=std::make_unique<Song>(s);both->storage.collect=true;
    fs::rename(source,root/"saved.wav");
    saveSong(*both,shared);
    CHECK(readSong(shared)==*both && read(storage::localFile(shared,original.sha256,false))==read(other));
    CHECK(std::distance(fs::directory_iterator(alias/"Audio"),fs::directory_iterator())==1);
    fs::rename(root/"saved.wav",source);
    auto bad=raw;bad.back()^=1;write(other,bad);
    s.storage.collect=true;
    s.tracks[0].sample.data=s.tracks[1].sample.data=s.tracks[2].sample.data;
    const auto lastGood=read(link);
    reject([&]{saveSong(s,link);});
    CHECK(read(link)==lastGood && read(source)==read(wav.string()+".old"));
    fs::remove_all(root);
    std::cout<<"Folder: 24-bit original, portable and local-only links, missing/relink, SF2, aliases, blocked writes, legacy v17, workers passed\n";
}
