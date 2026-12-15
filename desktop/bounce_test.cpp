// SPDX-License-Identifier: GPL-3.0-only
#include "bounce.hpp"
#include "wave_header.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>

using namespace ayaori;
using namespace ui::bounce;
#define CHECK(test) do{if(!(test))throw std::runtime_error("Failed: " #test);}while(false)

namespace {
void put(const QString& path,QByteArray bytes){
    QFile file(path);CHECK(file.open(QIODevice::WriteOnly));CHECK(file.write(bytes)==bytes.size());
}
QByteArray read(const QString& path){
    QFile file(path);CHECK(file.open(QIODevice::ReadOnly));return file.readAll();
}
void rejects(auto f,QString expected){
    try{f();}catch(const std::exception& e){
        // bounce::fail shows a native path; Qt file APIs use forward slashes.
        // Match the exact reported file, not just its name or a directory.
        const auto actual=QString::fromUtf8(e.what());
        const bool matches=QDir::isAbsolutePath(expected)
            ? actual.startsWith(QDir::toNativeSeparators(expected)+": ")
            : actual.contains(expected);
        if(!matches)throw std::runtime_error(("Expected "+expected+", got "+actual).toStdString());
        return;
    }
    throw std::runtime_error("Expected export failure");
}
}
int main(int argc,char** argv)try{
    QCoreApplication app(argc,argv);
    QTemporaryDir tmp;CHECK(tmp.isValid());
    CHECK(outputPath("Night.v2.WAV",".flac")=="Night.v2.flac");
    CHECK(outputPath("Night.v2.WAV",".wav")=="Night.v2.WAV");
    CHECK(outputPath("Night.v2",".opus")=="Night.v2.opus");
    for(int i=1;i<FormatCount;++i)CHECK(!codecProblem(Format(i),tmp.path()).isEmpty());
    auto song=demo();song.info.title="夜の路線";song.info.notes="SECRET";song.info.track=3;song.info.tracks=8;
    const auto base=tmp.filePath("テスト.v2");
    const auto wav=base+".wav";
    Formats f;f.includeTags=true;
    ExportSpec spec;spec.first=61;spec.end=PPQ;spec.channels=1;spec.rate=44100;
    auto first=prepare(song,base,spec,f);
    CHECK(first.files.size()==1 && first.files.first().file==wav && first.collisions().isEmpty());
    ExportMonitor progress;render(first,song,&progress);
    const auto bytes=read(wav);
    CHECK(bytes.startsWith("RIFF") && bytes.contains("id3 ") && bytes.contains("夜の路線") && !bytes.contains("SECRET"));
    CHECK(progress.permille==1000);
    rejects([&]{render(first,song,&progress);},wav);
    auto approved=prepare(song,wav,spec,f);CHECK(approved.collisions()==QStringList{wav});
    progress.cancel=true;
    rejects([&]{render(approved,song,&progress);},"cancelled");CHECK(read(wav)==bytes);progress.cancel=false;
    put(wav,"changed while confirming");
    rejects([&]{render(approved,song,&progress);},wav);
    CHECK(read(wav)=="changed while confirming");
    f.includeTags=false;render(prepare(song,wav,spec,f),song,&progress);
    CHECK(!read(wav).contains("id3 "));
    f.includeTags=true;song.info.title.clear();song.info.track=song.info.tracks=0;
    render(prepare(song,wav,spec,f),song,&progress);
    CHECK(!read(wav).contains("id3 ") && !read(wav).contains("SECRET"));
    auto protectedBytes=read(wav);
    // A project may refer to a missing external effect. Never publish an
    // unprocessed copy over a previously successful export in that case.
    {
        auto unavailable=std::make_unique<Song>(song);
        devices::Neptunia fx;
        fx.binarySha=std::string(64,'c');
        fx.enabled=true;
        CHECK(unavailable->rack.bus[devices::Master].insert(0,fx,100));
        auto batch=prepare(*unavailable,wav,spec,f);
        rejects([&]{render(batch,*unavailable,&progress);},"Relink");
        CHECK(read(wav)==protectedBytes);
        bool consulted=false;
        auto denied=[&](int,const devices::Slot&,int)->std::unique_ptr<devices::ExternalEffect>{
            consulted=true;
            throw std::runtime_error("Unavailable external effect");
        };
        rejects([&]{render(batch,*unavailable,&progress,{},{},{},denied);},"Unavailable external effect");
        CHECK(consulted && read(wav)==protectedBytes);
    }
    f.enabled.fill(true);
    int present=0;
    for(int i=0;i<FormatCount;++i)if(codecProblem(Format(i),codecRoot()).isEmpty())present|=1<<i;
    if(present!=15){
        auto unavailable=prepare(song,wav,spec,f);
        auto missing=std::find_if(unavailable.files.begin(),unavailable.files.end(),
            [&](const auto& target){return !(present&(1<<target.format));});
        rejects([&]{render(unavailable,song,&progress);},missing->file);
        CHECK(read(wav)==protectedBytes);
        CHECK(!QFileInfo::exists(base+".flac") && !QFileInfo::exists(base+".mp3") && !QFileInfo::exists(base+".opus"));
    }
    for(int mask=1;mask<=15;++mask){
        for(int i=0;i<FormatCount;++i)f.enabled[i]=(mask&(1<<i))!=0;
        auto batch=prepare(song,wav,spec,f);
        CHECK(batch.files.size()==f.count());
        if((mask&present)==mask)render(batch,song,&progress);
    }
    f={};spec.source=Bus::Stems;
    auto stems=prepare(song,base,spec,f);render(stems,song,&progress);
    CHECK(stems.files.size()==song.trackCount());
    for(const auto& item:stems.files)CHECK(read(item.file).startsWith("RIFF"));
    rejects([&]{(void)prepare(song,base,spec,f);},base);
    spec.source=Bus::Mix;spec.encoding=Encoding::Midi1;
    auto midi=prepare(song,wav,spec,f);render(midi,song,&progress);CHECK(read(base+".mid").startsWith("MThd"));
    CHECK(QDir(tmp.path()).entryList({".ayaori-export-*"},QDir::Dirs|QDir::Hidden).isEmpty());
    std::cout<<"Export transactions, tagged/unlabeled WAV, MIDI, stems, all available format sets; mask "<<present<<"\n";
    return 0;
}catch(const std::exception& e){
    std::cerr<<"Export matrix: "<<e.what()<<'\n';
    return 1;
}
