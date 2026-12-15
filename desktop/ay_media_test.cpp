// SPDX-License-Identifier: GPL-3.0-only
#include "ay_runtime.hpp"
#include "../project.hpp"
#include "../portable/dialog.hpp"
#include "../src/devices/factory_bank.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFileInfo>
#include <fstream>
#include <iostream>

using namespace ayaori;
namespace native=ui::native;
namespace fs=std::filesystem;
static void need(bool ok,const char* check){
    if(!ok)throw std::runtime_error(check);
}
#define NEED(condition) need(bool(condition),#condition)
template<class F> void reject(F f){
    bool thrown=false;
    try {f();} catch(const std::runtime_error&){thrown=true;}
    NEED(thrown);
}
int main(int argc,char* argv[])try{
    QCoreApplication app(argc,argv);
    NEED(argc==2);
    const QString package=QFileInfo(QString::fromLocal8Bit(argv[1])).canonicalFilePath();
    const auto meta=sdk::inspect(portable::filePath(package));
    NEED(meta.status==sdk::Status::ok && meta.meta.id=="org.ayaori.ivory-cart");
    const auto approved=native::inspect(package,QString::fromStdString(meta.meta.id),QString::fromStdString(meta.meta.sha256));
    reject([&]{auto bad=approved;bad.pin=QString(64,'0');native::Program p(bad);});
    native::Program p(approved);
    NEED(p.acceptsMedia() && p.module->api().version==std::string("1.0.0"));

    QTemporaryDir dir;NEED(dir.isValid());
    const fs::path home=fs::canonical(portable::filePath(dir.path()));
    const auto bytes=devices::factoryBank();
    auto bankFile=[&](const fs::path& path,const auto& data){
        std::ofstream out(path,std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()),std::streamsize(data.size()));
        out.close();NEED(out.good());
    };
    const auto file=home/"Original.sf2",wrong=home/"Other.sf2";
    bankFile(file,bytes);
    auto altered=bytes;NEED(altered.size()>10);altered.back()^=1;
    bankFile(wrong,altered);
    auto bank=sdk::Bank::read(file),other=sdk::Bank::read(wrong);
    NEED(bank->key()!=other->key() && bank->view().data==bank->bytes().data());
    sdk::Instance instance(*p.module,Rate);
    auto empty=p.binding(instance.save());
    NEED(native::synthesize(p,empty,Rate,Rate,{{0,AY_ON,0,1,0,60,1,0}}).stem->chunks.empty());
    NEED(instance.bind(bank) && instance.set(9409,135));
    auto bound=p.binding(instance.save(),bank->key());
    auto song=Song::blank();song.minimumTicks=0;NEED(song.activate(0));
    auto& lane=song.tracks[0];
    lane.ay.binding=std::make_shared<AyBinding>(bound);
    lane.clips[0].notes.push_back({song.nextId++,0,PPQ,60,100});
    song.tracks[0].gain=100;
    NEED(song.valid());
    auto first=native::render(p,song,0,Rate,0,false,{},bank).stem;
    NEED(first && !first->chunks.empty());
    reject([&]{(void)native::render(p,song,0,Rate);});
    reject([&]{(void)native::render(p,song,0,Rate,0,false,{},other);});

    sdk::MediaStore store(home);
    NEED(store.persist(bank).get()==bank);
    const auto manifest=home/"Song.ayaori";
    saveSong(song,manifest);
    NEED(fs::is_regular_file(home/"media"/(bank->key()+".bin")));
    const auto encoded=encode(song);
    NEED(encoded.find("Original.sf2")==std::string::npos && encoded.find(home.string())==std::string::npos);
    NEED(encoded.find(bank->key())!=std::string::npos);
    int schema=0;
    auto back=readSong(manifest,&schema);
    NEED(back==song && schema==17);
    const auto restored=native::render(p,back,0,Rate,0,false,{},store.open(bank->key()).get()).stem;
    NEED(first->frames==restored->frames && first->chunks.size()==restored->chunks.size());
    for(size_t i=0;i<first->chunks.size();++i)
        NEED(first->chunks[i].index==restored->chunks[i].index && first->chunks[i].pcm==restored->chunks[i].pcm);
    auto mutate=[&](std::string old,std::string next){
        auto damaged=encoded;
        const auto at=damaged.find(old);NEED(at!=std::string::npos);
        damaged.replace(at,old.size(),next);reject([&]{(void)decode(damaged);});
    };
    mutate(bank->key(),std::string(64,'A'));
    mutate(bank->key(),"../../Original.sf2");
    const auto row="[1,\""+bank->key()+"\"]";
    mutate(row,row+","+row);
    mutate(row,"[2,\""+bank->key()+"\"]");
    auto legacy=song;legacy.tracks[0].ay.binding=std::make_shared<AyBinding>(empty);
    NEED(decode(encode(legacy),&schema)==legacy && schema<17);
    std::cout << "Ivory Cart v1.0: trusted processor, source-free bank restore, exact PCM, no invalid pin accepted\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
