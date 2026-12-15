// SPDX-License-Identifier: GPL-3.0-only
#include "preferences.hpp"
#include "tests/catalog_probe.hpp"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QElapsedTimer>
#include <QMimeData>
#include <QSet>
#include "library.hpp"
#include "../third_party/ayplug/catalog.hpp"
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
    REQUIRE(p.theme==Theme::Graphite && p.accent==Accent::Automatic && p.folders.systemVst3);
    REQUIRE(p.startupSound && p.startupWav.isEmpty());
    p.startupSound=false;p.startupWav=dir.filePath("音声.wav");
    p.theme=Theme::Midnight;p.accent=Accent::Lilac;p.folders.systemVst3=false;
    REQUIRE(p.folders.add(Source::Plugins,dir.filePath("音源"))==FolderResult::Added);
    REQUIRE(p.folders.add(Source::Samples,dir.filePath("DRUMS /06"))==FolderResult::Added);
    REQUIRE(writePreferences(path,p) && readPreferences(path)==p);
    p.folders.remove(Source::Samples,0);
    REQUIRE(writePreferences(path,p) && readPreferences(path)==p);
    REQUIRE(replace(R"({"version":2,"plugins":[null,7,"relative",""],"samples":"ignored","touch":true})"));
    REQUIRE(readPreferences(path).folders==Folders() && readPreferences(path).touch);
    REQUIRE(replace(R"({"version":2,"bufferFrames":128,"plugins":["/legacy"]})"));
    auto migrated=readPreferences(path);
    REQUIRE(migrated.bufferFrames==128 && migrated.folders.systemVst3 && migrated.theme==Theme::Graphite);
#ifndef Q_OS_WIN
    REQUIRE(migrated.folders.paths(Source::Plugins)==QStringList{"/legacy"});
#endif
    REQUIRE(replace(R"({"version":3,"theme":999,"accent":-1,"systemVst3":"wrong","startupSound":"wrong","startupWav":"relative.wav"})"));
    REQUIRE(readPreferences(path)==Preferences{});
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
    REQUIRE(put(d.filePath("Reed.ayplug/Internal.WAV"),"not a loose sample"));
    REQUIRE(put(d.filePath("Lost.ayplug/manifest.json"),QByteArray(manifest).replace("Reed","Lost")));
    REQUIRE(put(d.filePath("Oversized.ayplug/manifest.json"),QByteArray(4097,'!')));
    REQUIRE(put(d.filePath("Piano.vst3/ignored.dll"),"internal"));
    REQUIRE(root.mkdir("Echo.ayplug"));
    REQUIRE(put(d.filePath("Echo.ayplug/manifest.json"),QByteArray(manifest)
        .replace("Reed","Echo").replace("instrument","effect").replace("inputs\":0","inputs\":2")
        .replace("true","false")));
    REQUIRE(put(d.filePath("Echo.ayplug/Echo.so"),"not a library"));
    REQUIRE(root.mkpath("Reed.ayplug.data/org.ayaori.reed/Files"));
    REQUIRE(put(d.filePath("Reed.ayplug.data/org.ayaori.reed/Files/NotAPlugin.dll"),"private data"));
    REQUIRE(root.mkpath("Ayaori.data/Plugins/org.ayaori.kinu/Presets"));
    REQUIRE(put(d.filePath("Ayaori.data/Plugins/org.ayaori.kinu/Presets/DoNotIndex.clap"),"private data"));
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
    roots.add(Source::Plugins,d.filePath("Reed.ayplug")); // the package itself is a terminal node
    roots.add(Source::Plugins,d.filePath("Reed.ayplug.data"));
    roots.add(Source::Samples,d.filePath("Reed.ayplug"));
    roots.add(Source::Samples,d.path());
    roots.add(Source::Samples,d.filePath("offline"));
    const auto flag=std::make_shared<std::atomic_bool>();
    const auto scan=discover(roots,flag);
    REQUIRE(scan.entries.size()==10 && scan.warnings.size()==1 && !scan.truncated);
    int voices=0,samples=0,bad=0;
    for(const auto& e:scan.entries){
        // The metadata path must not execute (or even hash) a matching module.
        if(e.name=="Reed" && ayaori::sdk::platform()=="linux-x86_64"){
            REQUIRE(e.available() && e.device==Device::Ayplug && e.ayId=="org.ayaori.reed" && e.ayPin.size()==64);
        }else REQUIRE(!e.available() && !e.reason.isEmpty());
        if(e.name=="Reed")REQUIRE(e.role==Role::Instrument && e.detail.contains("linux"));
        if(e.name=="Lost")REQUIRE(e.reason.contains("Missing"));
        if(e.name=="Echo"){
            REQUIRE(e.role==Role::Effect && !pluginEntry(e));
            if(ayaori::sdk::platform()=="linux-x86_64")REQUIRE(e.reason.contains("Unsupported AyPlug processor profile"));
        }
        if(e.role==Role::Instrument)voices++;
        if(e.role==Role::Sample)samples++;
        if(e.reason.startsWith("Invalid"))bad++;
    }
    REQUIRE(voices==2 && samples==3 && bad==3);
    flag->store(true);
    REQUIRE(discover(roots,flag).entries.isEmpty());
    return 0;
}
int vstCatalogTest(){
    QTemporaryDir d;REQUIRE(d.isValid());
    QDir root(d.path());
    workflow::CatalogProbe categories;
    REQUIRE(categories.write(root));
    const auto& [bundle,binary,info,header]=categories;
    Folders roots;
    roots.add(Source::Plugins,d.path());
    roots.add(Source::Plugins,bundle);
    auto stop=std::make_shared<std::atomic_bool>(false);
    auto scan=discover(roots,stop,{true,false});
    REQUIRE(scan.entries.size()==2 && scan.warnings.isEmpty());
    auto fx=scan.entries.at(0),synth=scan.entries.at(1);
    REQUIRE(fx.name=="Late" && fx.role==Role::Effect && fx.available());
    REQUIRE(synth.name=="Écho" && synth.role==Role::Instrument && synth.available());
    REQUIRE(synth.detail.contains("Acme // works"));
    REQUIRE(synth.device==Device::Vst3 && synth.location==QFileInfo(bundle).canonicalFilePath());
    REQUIRE(synth.key!=fx.key && synth.vstClass.size()==32);
    REQUIRE(!discover(roots,stop).entries.front().available());
    REQUIRE(put(info,QByteArray(129*1024,'x')));
    scan=discover(roots,stop,{true,false});
    REQUIRE(scan.entries.size()==1 && scan.entries.front().role==Role::Unknown &&
            scan.entries.front().available() && scan.entries.front().vstClass.isEmpty());
    REQUIRE(QFile::remove(info)&&QFile::remove(binary));
    REQUIRE(!discover(roots,stop,{true,false}).entries.front().available());
#ifndef Q_OS_WIN
    REQUIRE(put(d.filePath("outside.so"),header+QByteArray(128,0)));
    REQUIRE(QFile::link(d.filePath("outside.so"),binary));
    REQUIRE(!discover(roots,stop,{true,false}).entries.front().available());
#endif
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
    const auto unavailable=model.index(initial);
    REQUIRE(!model.flags(unavailable).testFlag(Qt::ItemIsDragEnabled));
    REQUIRE(!model.mimeData({unavailable}));
    REQUIRE(QFile::remove(temp.filePath("Meter.vst3")));
    model.scan(b);
    REQUIRE(wait() && model.rowCount()==initial && model.revision()==61);
    {Library dropped;dropped.scan(b);}
    QCoreApplication::processEvents();
    return 0;
}
int registryTest(){
    Library model;
    REQUIRE(!model.rowCount() && !model.entry(0));
    // A blank app and an empty rescan have identical inventories.
    model.scan({});
    QElapsedTimer clock;clock.start();
    while(model.scanning() && clock.elapsed()<5000)QCoreApplication::processEvents(QEventLoop::AllEvents,10);
    REQUIRE(!model.scanning() && model.revision()==1 && model.rowCount()==0);
    for(const auto type:{Device::Native,Device::Kinu,Device::MidiOut,Device::Factory,
                         Device::Insert,Device::Wave,Device::Font,Device::External,
                         Device::Ayplug,Device::Vst3}){
        for(const auto role:{Role::Effect,Role::Instrument,Role::Unknown,Role::Sample}){
            Entry e{"id","Name","Category","Detail",{},role,type,{}};
            const bool classified=role==Role::Effect || role==Role::Instrument;
            REQUIRE(pluginEntry(e)==((classified && type==Device::Vst3) ||
                                     (type==Device::Ayplug && role==Role::Instrument)));
            e.reason="Unsupported";REQUIRE(!pluginEntry(e));
        }
    }
    return 0;
}
int main(int argc,char** argv){
    QCoreApplication app(argc,argv);
    auto test=app.arguments().value(1);
    if(test=="paths")return foldersTest();
    if(test=="storage")return persistenceTest();
    if(test=="discover")return discoveryTest();
    if(test=="vst3")return vstCatalogTest();
    if(test=="async")return asyncTest();
    if(test=="registry")return registryTest();
    return 2;
}
