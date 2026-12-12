// SPDX-License-Identifier: GPL-3.0-only
#include "preferences.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QElapsedTimer>
#include <QSet>
#include "library.hpp"
#include "../src/devices/fx.hpp"
#include <cstdio>

#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;} } while(false)

using namespace ui;
int foldersTest(){
    QTemporaryDir tmp;REQUIRE(tmp.isValid());
    const auto folder=tmp.filePath("Синтез /波形");
    Folders f;
    REQUIRE(f.add(Source::Samples,folder+"/./sub/..")==FolderResult::Added);
    REQUIRE(f.paths(Source::Samples).front()==folder);
    REQUIRE(f.add(Source::Samples,folder+"/")==FolderResult::Duplicate);
    REQUIRE(f.add(Source::Plugins,folder)==FolderResult::Added);
    REQUIRE(!f.remove(Source::Samples,-1) && !f.remove(Source::Plugins,1));
    REQUIRE(f.remove(Source::Samples,0) && f.paths(Source::Plugins).size()==1);
    for(QString s:QStringList{"","   ","../bank",":/studio",folder+'\n',folder+QChar(0),folder+QString(1537,'x')})
        REQUIRE(f.add(Source::Plugins,s)==FolderResult::Invalid);
#ifdef Q_OS_WIN
    REQUIRE(f.add(Source::Plugins,folder.toLower())==FolderResult::Duplicate);
#else
    REQUIRE(f.add(Source::Plugins,folder.toLower())==FolderResult::Added);
#endif
    for(int i=0;i<Folders::limit;++i)
        REQUIRE(f.add(Source::Samples,folder+QString::number(i))==FolderResult::Added);
    REQUIRE(f.add(Source::Samples,folder)==FolderResult::Full);
    return 0;
}
int persistenceTest(){
    QTemporaryDir dir;REQUIRE(dir.isValid());
    const auto path=dir.filePath("pref.json");
    QFile file(path);
    auto replace=[&](QByteArray body){
        if(!file.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
        bool ok=file.write(body)==body.size();file.close();return ok;
    };
    REQUIRE(replace(R"({"version":1,"touch":true,"bufferFrames":256,"velocity":101,"outputId":"YWJj"})"));
    auto p=readPreferences(path);
    REQUIRE(p.folders==Folders() && p.outputId=="abc" && p.velocity==101 && p.touch && p.bufferFrames==256);
    REQUIRE(p.folders.add(Source::Plugins,dir.filePath("音源"))==FolderResult::Added);
    REQUIRE(p.folders.add(Source::Samples,dir.filePath("DRUMS /06"))==FolderResult::Added);
    REQUIRE(writePreferences(path,p) && readPreferences(path)==p);
    p.folders.remove(Source::Samples,0);
    REQUIRE(writePreferences(path,p) && readPreferences(path)==p);
    REQUIRE(replace(R"({"version":2,"plugins":[null,7,"relative",""],"samples":"ignored","touch":true})"));
    REQUIRE(readPreferences(path).folders==Folders() && readPreferences(path).touch);
    for(const auto& damaged:{QByteArray("garbage"),QByteArray("{\"version\":99}"),QByteArray(550000,'A')}){
        REQUIRE(replace(damaged) && readPreferences(path)==Preferences() && !writePreferences(path,p));
        REQUIRE(file.open(QIODevice::ReadOnly) && file.readAll()==damaged);file.close();
    }
    return 0;
}
static bool put(const QString& path,const QByteArray& data){
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data)==data.size();
}
int discoveryTest(){
    QTemporaryDir d;REQUIRE(d.isValid());
    QDir root(d.path());
    for(QString s:{"kit","Reed.ayplug","Lost.ayplug","Oversized.ayplug","Piano.vst3","nested"})
        REQUIRE(root.mkdir(s));
    QByteArray manifest=R"({"format":"ayplug","abi":2,"id":"org.ayaori.reed","name":"Reed","vendor":"Ayaori","version":"1.0.0","role":"instrument","target":"linux-x86_64","module":"Reed.so","sha256":"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef","inputs":0,"outputs":2,"midi":true})";
    REQUIRE(put(d.filePath("Reed.ayplug/manifest.json"),manifest));
    REQUIRE(put(d.filePath("Reed.ayplug/Reed.so"),"not a library"));
    REQUIRE(put(d.filePath("Lost.ayplug/manifest.json"),QByteArray(manifest).replace("Reed","Lost")));
    REQUIRE(put(d.filePath("Oversized.ayplug/manifest.json"),QByteArray(4097,'!')));
    REQUIRE(put(d.filePath("Piano.vst3/ignored.dll"),"internal"));
    REQUIRE(put(d.filePath("other.CLAP"),"not a module"));
    REQUIRE(put(d.filePath("nested/Empty.dll"),{}));
    REQUIRE(put(d.filePath("kit/Bad.WAV"),"irrelevant"));
    REQUIRE(put(d.filePath("kit/Unsupported.flac"),"not loaded"));
    REQUIRE(put(d.filePath("kit/broken.sf2"),"RIFF"));
    REQUIRE(put(d.filePath("kit/skip.zip"),"skip"));
#ifndef Q_OS_WIN
    REQUIRE(QFile::link(d.path(),d.filePath("kit/loop")));
    REQUIRE(QFile::link(d.filePath("other.CLAP"),d.filePath("nested/link.clap")));
#endif
    Folders roots;
    roots.add(Source::Plugins,d.path());
    roots.add(Source::Samples,d.filePath("kit"));
    roots.add(Source::Plugins,d.filePath("nested"));
    roots.add(Source::Samples,d.path());
    roots.add(Source::Samples,d.filePath("offline"));
    const auto flag=std::make_shared<std::atomic_bool>();
    const auto scan=discover(roots,flag);
    REQUIRE(scan.entries.size()==9 && scan.warnings.size()==1 && !scan.truncated);
    int voices=0,samples=0,bad=0;
    for(const auto& e:scan.entries){
        REQUIRE(!e.available() && !e.reason.isEmpty());
        if(e.name=="Reed")REQUIRE(e.role==Role::Instrument && e.detail.contains("linux"));
        if(e.name=="Lost")REQUIRE(e.reason.contains("Missing"));
        if(e.role==Role::Instrument)voices++;
        if(e.role==Role::Sample)samples++;
        if(e.reason.startsWith("Invalid"))bad++;
    }
    REQUIRE(voices==3 && samples==2 && bad==3);
    flag->store(true);
    REQUIRE(discover(roots,flag).entries.isEmpty());
    return 0;
}
int asyncTest(){
    QTemporaryDir temp;REQUIRE(temp.isValid());
    Library model;
    const auto initial=model.rowCount();
    Folders a,b;
    a.add(Source::Plugins,temp.filePath("not-there"));
    b.add(Source::Plugins,temp.path());
    REQUIRE(put(temp.filePath("Meter.vst3"),"not a library"));
    int resets=0;
    QObject::connect(&model,&QAbstractItemModel::modelReset,&model,[&]{++resets;});
    for(int i=0;i<60;++i)model.scan(i==59?b:a);
    REQUIRE(model.scanning() && model.rowCount()==initial && resets==60);
    auto wait=[&]{
        QElapsedTimer clock;clock.start();
        while(model.scanning() && clock.elapsed()<5000)QCoreApplication::processEvents(QEventLoop::AllEvents,10);
        return !model.scanning();
    };
    REQUIRE(wait() && resets==61 && model.revision()==60 && model.warnings().isEmpty());
    REQUIRE(model.rowCount()==initial+1 && model.entry(initial)->name=="Meter");
    REQUIRE(QFile::remove(temp.filePath("Meter.vst3")));
    model.scan(b);
    REQUIRE(wait() && model.rowCount()==initial && model.revision()==61);
    {Library dropped;dropped.scan(b);}
    QCoreApplication::processEvents();
    return 0;
}
int registryTest(){
    Library model;
    int fx=0,instruments=0;
    QSet<QString> keys;
    for(int i=0;i<model.rowCount();++i){
        auto e=model.entry(i);
        REQUIRE(e && e->available() && !e->detail.isEmpty() && !keys.contains(e->key));
        keys.insert(e->key);
        if(e->role==Role::Effect){
            const auto* def=ayaori::devices::describeFx(e->key.toStdString());
            REQUIRE(def && def->latencyFrames==0);
            ++fx;
        }else if(e->role==Role::Instrument)++instruments;
    }
    REQUIRE(fx==int(ayaori::devices::FxCatalog.size()) && instruments>=2 && keys.contains("factory"));
    return 0;
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    auto test=app.arguments().value(1);
    if(test=="paths")return foldersTest();
    if(test=="storage")return persistenceTest();
    if(test=="discover")return discoveryTest();
    if(test=="async")return asyncTest();
    if(test=="registry")return registryTest();
    return 2;
}
