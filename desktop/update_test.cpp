// SPDX-License-Identifier: GPL-3.0-only
// This executable has no network implementation. Fixtures contain inert,
// synthetic headers, not a loadable processor. Never call dlopen on them.
#include "update_internal.hpp"
#include "../third_party/ayplug/include/ayaori/aypreset.hpp"
#include "library.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QtEndian>
#include <stdexcept>
#include <algorithm>

namespace ui::updates::detail {
Transport fake;
QByteArray fetch(const QUrl& url,qint64 limit,const Stop& stop,const Received& cb) {
    return fake(url,limit,stop,cb);
}
}
namespace {
using namespace ui::updates;
using namespace ui::updates::detail;
int assertions=0;
void test(bool condition,const char* expression,int line) {
    ++assertions;
    if (!condition) throw std::runtime_error(std::to_string(line)+": "+expression);
}
#define CHECK(x) test(bool(x),#x,__LINE__)

QByteArray hash(const QByteArray& bytes) {
    return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();
}
QByteArray read(const QString& path) {
    QFile f(path);
    CHECK(f.open(QIODevice::ReadOnly));
    return f.readAll();
}
void write(const QString& path,const QByteArray& bytes) {
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly|QIODevice::NewOnly));
    CHECK(f.write(bytes)==bytes.size());
}
QStringList list(const QString& root) {
    return QDir(root).entryList(QDir::AllEntries|QDir::NoDotAndDotDot|QDir::Hidden,QDir::Name);
}
QString temp(const QTemporaryDir& folder) {
    CHECK(folder.isValid());
    return QDir(folder.path()).canonicalPath();
}
void put32(QByteArray& data,int position,quint32 value) {
    qToLittleEndian(value,data.data()+position);
}
void u16(QByteArray& data,quint16 value) {
    data.append(char(value));data.append(char(value>>8));
}
void u32(QByteArray& data,quint32 value) {
    u16(data,value&65535);u16(data,value>>16);
}
quint32 crc(const QByteArray& data) {
    quint32 c=~quint32(0);
    for (unsigned char ch : data) {
        c^=ch;
        for (int n=0;n<8;++n) c=(c>>1)^((c&1)?0xedb88320u:0);
    }
    return ~c;
}
struct Member {
    QString name;
    QByteArray contents;
    quint32 attributes=quint32(0100644)<<16;
    bool deflate=false;
};
using Files=QList<Member>;
QByteArray archive(const Files& files) {
    QByteArray body, table;
    for (const Member& m : files) {
        const auto start=body.size();
        const auto name=m.name.toUtf8();
        QByteArray payload;
        if (m.deflate) {
            // Single final uncompressed block inside a DEFLATE stream.
            payload.append(char(1));
            u16(payload,m.contents.size());u16(payload,~m.contents.size());
        }
        payload+=m.contents;
        u32(body,0x04034b50);
        u32(table,0x02014b50);u16(table,0x0314);
        for (auto* p : {&body,&table}) {
            u16(*p,20);u16(*p,0);u16(*p,m.deflate?8:0);u32(*p,0);
            u32(*p,crc(m.contents));u32(*p,payload.size());u32(*p,m.contents.size());
            u16(*p,name.size());u16(*p,0);
        }
        u16(table,0);u16(table,0);u16(table,0);
        u32(table,m.attributes);u32(table,start);
        body+=name;body+=payload;table+=name;
    }
    auto size=body.size();
    body+=table;u32(body,0x06054b50);u32(body,0);
    u16(body,files.size());u16(body,files.size());u32(body,table.size());u32(body,size);u16(body,0);
    return body;
}
QByteArray binary(const QString& target,bool executable=false) {
    QByteArray bytes(256,0);
    if (target.startsWith("windows")) {
        bytes[0]='M';bytes[1]='Z';put32(bytes,60,64);
        bytes[64]='P';bytes[65]='E';put32(bytes,68,0x8664);
        put32(bytes,86,executable?0x020b0000u:0x020b2000u);
    } else {
        bytes.replace(0,6,QByteArray("\177ELF\002\001",6));
        put32(bytes,16,0x003e0003);
    }
    return bytes;
}
QByteArray json(const QJsonObject& o) {return QJsonDocument(o).toJson(QJsonDocument::Compact);}
struct Fixture {
    Asset a;
    Files files;
    QByteArray zip;
    explicit Fixture(QString id,QString version,QString target=platform(),bool wrapped=false) {
        if (id=="studio") {
            a.spec=allowlist().last();
            a.product.id="studio";
            a.product.studio=true;
            a.product.available=true;
            a.product.name="Ayaori Studio";
            a.product.installedVersion="0.1.0";
            a.target=target;
            auto bytes=binary(target,true);
            QString prefix=wrapped?"AyaoriStudio/":"";
            files={{prefix+(target.startsWith("windows")?"AyaoriStudio.exe":"AyaoriStudio"),bytes},
                   {prefix+"release.json",json({{"format","ayaori-studio"},{"target",target},
                       {"version",version},{"sha256",QString::fromLatin1(hash(bytes))}})}};
        } else {
            a=bundled(target).value(id);
            a.product.available=true;
            const auto mod=a.spec.stem+(target.startsWith("windows")?".dll":".so");
            const auto dsp=binary(target);
            const auto base=a.spec.bundle()+"/";
            const auto editor="Mock"+mod;
            const auto asset=QByteArray("fixture");
            const auto pin=QString::fromLatin1(hash(dsp));
            files={{base+"manifest.json",json({{"format","ayplug"},{"abi",2},
                  {"id",a.spec.pluginId},{"name",a.spec.name},{"vendor","Ayaori"},
                  {"version",version},{"role","instrument"},{"target",target},{"module",mod},
                  {"sha256",pin},{"inputs",0},{"outputs",2},{"midi",true}})},
                  {base+mod,dsp,quint32(0100755)<<16,true},
                  {base+"editor.json",json({{"format","ayeditor"},{"abi",1},
                  {"id",a.spec.pluginId},{"backend","qt6-widgets"},{"processorSha256",pin},
                  {"module",editor},{"sha256",pin},{"asset","resources/mock.glb"},
                  {"assetSha256",QString::fromLatin1(hash(asset))}})},
                  {base+editor,dsp},{base+"resources/mock.glb",asset},
                  {"Source/.github/workflows/test.yml","not installed"},{"Demo/clip.mid","not installed"}};
        }
        a.product.version=version;
        pack();
    }
    void pack(){bind(archive(files));}
    void bind(QByteArray bytes){zip=bytes;a.product.bytes=zip.size();a.digest=hash(zip);}
    QJsonObject metadata() const {
        auto file=QJsonObject{{"name",a.spec.filename(a.target,a.product.version)},
                              {"size",zip.size()},{"state","uploaded"},
                              {"digest","sha256:"+QString::fromLatin1(a.digest)},
                              {"browser_download_url",a.url().toString()}};
        return {{"draft",false},{"prerelease",false},{"tag_name","v"+a.product.version},
                {"published_at","2026-01-01T00:00:00Z"},
                {"html_url",a.spec.page()+"/tag/v"+a.product.version},{"assets",QJsonArray{file}}};
    }
};
Transport payloads(const QList<Fixture>& examples,int& requests) {
    return [examples,&requests](const QUrl& url,qint64 size,const Stop& stop,const Received& cb) {
        ++requests;
        for (const auto& fixture : examples) {
            if (fixture.a.url()!=url) continue;
            require(size==fixture.zip.size(),"unexpected byte limit");
            checkpoint(stop);
            if (cb) cb(size);
            return fixture.zip;
        }
        throw Problem{"Unexpected request."};
    };
}
template<typename F> void reject(F&& operation) {
    bool rejected=false;
    try {operation();} catch (const Problem&) {rejected=true;}
    CHECK(rejected);
}
void invalid(const Fixture& example) {
    QTemporaryDir folder;
    auto output=temp(folder);
    reject([&]{extract(example.a,example.zip,output,Stop{false});});
}
void testArchive() {
    Fixture fx("ginny","1.1.0");
    const auto base="Ginny.ayplug/";
    for (const QString name: {"../outside","/tmp/x","C:/x","a/../x","a//b","a/./b",
             "C:x","a\\b","NUL","coM1.txt","aux.t","dir. /x","bad./x","name:stream",
             "safe/.hidden","file ","folder./evil","x.ayplug/lure.dll","MANIFEST.JSON","mAnIfEsT.json/dir",
             "resources","Resources/readme","resources/mock.glb","x~1.dll"}) {
        Fixture bad=fx;
        bad.files.append(Member{base+name,"bad"});
        bad.pack();
        invalid(bad);
    }
    for (auto mode : {quint32(0120777)<<16,quint32(0010644)<<16,quint32(0104755)<<16,quint32(0x0400)}) {
        auto bad=fx;bad.files[1].attributes=mode;bad.pack();invalid(bad);
    }
    auto bad=fx;bad.zip[10]^=1;invalid(bad); // pinned archive mismatch
    bad=fx;bad.zip[30]='x';bad.bind(bad.zip);invalid(bad); // local/central mismatch
    bad=fx;bad.zip[6]=1;bad.bind(bad.zip);invalid(bad);
    bad=fx;bad.bind(bad.zip.chopped(3));invalid(bad);
    bad=fx;bad.bind(bad.zip+"junk");invalid(bad);
    bad=fx;bad.zip[bad.zip.indexOf("fixture")]^=1;bad.bind(bad.zip);invalid(bad); // CRC
    bad=fx;put32(bad.zip,22,0xfffffff0);bad.bind(bad.zip);invalid(bad);
    bad=fx;bad.files[0].contents.replace("\"abi\":2","\"abi\":1");bad.pack();invalid(bad);
    bad=fx;bad.files[0].contents.replace("org.ayaori.ginny","org.ayaori.nessie");bad.pack();invalid(bad);
    bad=fx;bad.files[0].contents.replace("1.1.0","9.5.4");bad.pack();invalid(bad);
    bad=fx;bad.files[1].contents[0]='!';bad.pack();invalid(bad); // valid ZIP, wrong DSP hash
    bad=fx;bad.files[3].contents[0]='!';bad.pack();invalid(bad); // editor
    bad=fx;bad.files[4].contents+="!";bad.pack();invalid(bad); // resource
    bad=fx;bad.files[2].contents.replace("resources/mock.glb","resources/../mock.glb");bad.pack();invalid(bad);
    bad=fx;bad.a.target="linux-arm64";invalid(bad);
    QTemporaryDir existing;
    const auto file=temp(existing)+"/manifest.json";
    write(file,"user data");
    reject([&]{extract(fx.a,fx.zip,temp(existing),Stop{false});});
    CHECK(read(file)=="user data");
    Fixture kinu("kinu","1.0.0");
    kinu.files.remove(2,3); // no companion: Kinu uses the Studio editor
    const auto data=QByteArray("factory media test");
    const auto id=hash(data);
    auto preset=ayaori::preset::encode("org.ayaori.kinu",std::array<uint8_t,1>{42},
                                      {"kinu",id.toStdString()});
    const auto packed=QByteArray(reinterpret_cast<const char*>(preset.data()),qsizetype(preset.size()));
    const auto bankPath="Kinu.ayplug/media/"+QString::fromLatin1(id)+".bin";
    const QString factoryPath="Kinu.ayplug/Presets/Test Factory.aypreset";
    kinu.files.append(Member{bankPath,data});
    kinu.files.append(Member{factoryPath,packed});
    kinu.pack();
    {
        QTemporaryDir fixture;
        extract(kinu.a,kinu.zip,temp(fixture),Stop{false});
        CHECK(read(temp(fixture)+"/Presets/Test Factory.aypreset")==packed);
        CHECK(read(temp(fixture)+"/media/"+QString::fromLatin1(id)+".bin")==data);
    }
    bad=kinu;bad.files.removeLast();bad.pack();invalid(bad); // lost factory presets
    bad=kinu;bad.files[bad.files.size()-2].contents="damaged";bad.pack();invalid(bad);
    bad=kinu;bad.files[bad.files.size()-2].name.replace("Kinu.ayplug/","");bad.pack();invalid(bad);
    bad=kinu;bad.files[bad.files.size()-1].contents[0]='X';bad.pack();invalid(bad);
    bad=kinu;bad.files.append(Member{"Kinu.ayplug/media/unreferenced.bin","orphan"});bad.pack();invalid(bad);
    bad=kinu;bad.files.append(Member{"Kinu.ayplug/editor.json","invalid"});bad.pack();invalid(bad);
    bad=fx;bad.files.remove(2,3);bad.pack();invalid(bad); // not a bypass for other instruments
    qInfo()<<"Archive checks passed:"<<assertions;
}
void testCatalog() {
    const auto items=Service::catalog();
    CHECK(items.size()==10);
    for (const QString target : {"windows-x86_64","linux-x86_64"}) {
        const auto choir=bundled(target).value("vesper-veil");
        CHECK(choir.product.available && choir.product.version=="1.0.0" &&
              choir.product.bytes>0 && choir.digest.size()==64 && choir.shippedInventory.size()==64);
        CHECK(choir.spec.bundle()=="VesperVeil.ayplug" && choir.spec.pluginId=="org.ayaori.vesperveil");
        CHECK(choir.url()==QUrl("https://github.com/Nyan33/ayaori-vesper-veil/releases/download/v1.0.0/VesperVeil-1.0.0-"+target+".zip"));
    }
    for (const QString target : {"linux-arm64","android-arm64"}) {
        const auto choir=bundled(target).value("vesper-veil");
        CHECK(!choir.product.available && choir.digest.isEmpty() && choir.shippedInventory.isEmpty());
    }
    for (const QString target : {"windows-x86_64","linux-x86_64"}) {
        const auto adagio=bundled(target).value("adagio");
        CHECK(adagio.product.available && adagio.product.version=="1.0.1" &&
              adagio.product.bytes>0 && adagio.digest.size()==64 && adagio.shippedInventory.size()==64);
        CHECK(adagio.spec.bundle()=="Adagio.ayplug" && adagio.spec.pluginId=="org.ayaori.adagio");
        CHECK(adagio.url()==QUrl("https://github.com/Nyan33/ayaori-adagio/releases/download/v1.0.1/Adagio-1.0.1-"+target+".zip"));
    }
    const auto adagio=bundled("linux-x86_64").value("adagio");
    for (const auto& target : {"linux-arm64","android-arm64"}) {
        const auto unavailable=bundled(target).value("adagio");
        CHECK(!unavailable.product.available && unavailable.product.bytes==0 && unavailable.digest.isEmpty() &&
              unavailable.shippedInventory.isEmpty() && unavailable.product.version=="1.0.1" &&
              !unavailable.product.reason.isEmpty());
    }
    CHECK(knownReleaseInventory("adagio","linux-x86_64","1.0.0").size()==64);
    CHECK(knownReleaseInventory("adagio","windows-x86_64","1.0.0").isEmpty());
    CHECK(knownReleaseInventory("adagio","linux-x86_64","1.0.2").isEmpty());
    const auto repackedAdagio=Fixture("adagio","1.0.0","linux-x86_64");
    reject([&]{(void)readRelease(adagio.spec,"linux-x86_64","0.1.0",json(repackedAdagio.metadata()));});
    const auto preview=Fixture("adagio","1.1.0","linux-x86_64");
    CHECK(readRelease(adagio.spec,"linux-x86_64","1.0.1",json(preview.metadata()))->product.available);
    const auto noWin=readRelease(adagio.spec,"windows-x86_64","1.0.1",json(preview.metadata()));
    CHECK(noWin && !noWin->product.available && noWin->digest.isEmpty());
    for (const QString target : {"windows-x86_64","linux-x86_64"}) {
        const auto forge=bundled(target).value("blanc-forge");
        CHECK(forge.product.available && forge.product.version=="1.0.1" &&
              forge.product.bytes>0 && forge.digest.size()==64 && forge.shippedInventory.size()==64);
        CHECK(forge.spec.bundle()=="BlancForge.ayplug" && forge.spec.pluginId=="org.ayaori.blanc-forge");
        CHECK(forge.url()==QUrl("https://github.com/Nyan33/ayaori-blanc-forge/releases/download/v1.0.1/BlancForge-1.0.1-"+target+".zip"));
        const auto stable=Fixture("blanc-forge","1.0.1",target);
        auto metadata=stable.metadata();
        auto shipped=metadata["assets"].toArray().first().toObject();
        shipped["size"]=forge.product.bytes;
        shipped["digest"]="sha256:"+QString::fromLatin1(forge.digest);
        metadata["assets"]=QJsonArray{shipped};
        const auto upgrade=readRelease(forge.spec,target,"1.0.0",json(metadata));
        CHECK(upgrade && upgrade->product.available && upgrade->digest==forge.digest);
        CHECK(!readRelease(forge.spec,target,"1.4.0",json(metadata)));
        bool retagRejected=false;
        try { (void)readRelease(forge.spec,target,"1.0.0",json(stable.metadata())); }
        catch (const Problem&) { retagRejected=true; }
        CHECK(retagRejected);
    }
    for (const auto& target : {"linux-arm64","android-arm64"}) {
        const auto unavailable=bundled(target).value("blanc-forge");
        CHECK(!unavailable.product.available && unavailable.product.bytes==0 && unavailable.digest.isEmpty() &&
              unavailable.shippedInventory.isEmpty() && unavailable.product.version=="1.0.1" &&
              !unavailable.product.reason.isEmpty());
    }
    const auto forge=bundled("windows-x86_64").value("blanc-forge");
    const auto laterPreview=Fixture("blanc-forge","1.1.0","windows-x86_64-preview");
    const auto noPreview=readRelease(forge.spec,"windows-x86_64","1.0.1",json(laterPreview.metadata()));
    CHECK(noPreview && !noPreview->product.available && noPreview->digest.isEmpty());
    CHECK(bundled("windows-x86_64").value("kinu").spec.filename("windows-x86_64","1.0.0")==
          "Kinu-1.0.0-Windows-x64.zip");
    CHECK(bundled("linux-x86_64").value("kinu").spec.filename("linux-x86_64","1.0.0")==
          "Kinu-1.0.0-Linux-x64.zip");
    for(const auto& target : {"linux-x86_64", "windows-x86_64"}) {
        const auto products=bundled(target);
        const auto kinu=products.value("kinu");
        CHECK(kinu.product.version=="1.0.0" &&
              kinu.product.releaseUrl.endsWith("/releases/tag/v1.0.0"));
        CHECK(kinu.product.available && kinu.product.reason.isEmpty() &&
              kinu.product.bytes>0 && !kinu.digest.isEmpty() && !kinu.shippedInventory.isEmpty());
        const auto ivory=products.value("ivory-cart");
        CHECK(ivory.product.version=="1.0.0" && ivory.product.available &&
              ivory.product.releaseUrl.endsWith("/releases/tag/v1.0.0"));
        CHECK(ivory.product.reason.isEmpty() && ivory.product.bytes>0 &&
              !ivory.digest.isEmpty() && !ivory.shippedInventory.isEmpty());
    }
    CHECK(allowedRedirect(QUrl("https://release-assets.githubusercontent.com/download?sig=x")));
    for(const auto& url:{"http://release-assets.githubusercontent.com/x",
                         "https://objects.githubusercontent.com.evil.example/x",
                         "https://u@objects.githubusercontent.com/x",
                         "https://objects.githubusercontent.com:8888/x","file:///tmp/x"})
        CHECK(!allowedRedirect(QUrl(url)));
    const Fixture fx("ginny","1.2.0");
    const auto parse=[&](const QJsonObject& o) {
        return readRelease(fx.a.spec,fx.a.target,"1.1.0",json(o));
    };
    auto good=fx.metadata();
    CHECK(parse(good)->digest==fx.a.digest);
    CHECK(!readRelease(fx.a.spec,fx.a.target,"1.2.0",json(good)));
    CHECK(!readRelease(fx.a.spec,fx.a.target,"1.3.0",json(good)));
    CHECK(!readRelease(fx.a.spec,fx.a.target,"1.0.0",{}));
    for(auto field:{"prerelease","draft"}){auto o=good;o[field]=true;CHECK(!parse(o));}
    auto altered=good;altered["html_url"]="https://example.org";reject([&]{parse(altered);});
    altered=good;altered["tag_name"]="v1.2.0-beta.1";reject([&]{parse(altered);});
    auto file=good["assets"].toArray().first().toObject();
    altered=good;altered["assets"]=QJsonArray{file,file};reject([&]{parse(altered);});
    auto changed=file;changed["browser_download_url"]="https://example.org/payload";
    altered["assets"]=QJsonArray{changed};reject([&]{parse(altered);});
    changed=file;changed.remove("digest");altered["assets"]=QJsonArray{changed};
    CHECK(!parse(altered)->product.available);
    changed=file;changed["size"]=512*MiB;altered["assets"]=QJsonArray{changed};
    reject([&]{parse(altered);});
    CHECK(!readRelease(fx.a.spec,"linux-arm64","1.0.0",json(good))->product.available);
    Fixture repacked("ginny","1.1.0");
    reject([&]{readRelease(fx.a.spec,fx.a.target,"1.0.0",json(repacked.metadata()));});
    qInfo()<<"Catalog checks passed, cumulative:"<<assertions;
}
void testTransactions() {
    QTemporaryDir folder,studioParent;
    const auto root=temp(folder),studioRoot=temp(studioParent);
    const auto package=root+"/Ginny.ayplug";
    const auto data=root+"/Ginny.ayplug.data";
    CHECK(QDir().mkdir(data));
    write(data+"/user.aypreset","personal");
    Fixture ginny("ginny","1.1.0"),nessie("nessie","1.1.0"),next("ginny","1.2.0");
    next.a.product.installedVersion="1.1.0";
    int calls=0;
    const auto get=payloads({ginny,nessie,next},calls);
    const Stop go=false;
    const auto before=list(root);
    CHECK(apply({},root,{},go,get,{}).ok && calls==0 && list(root)==before);
    CHECK(!apply({ginny.a},"relative",{},go,get,{}).ok && calls==0);
    CHECK(!apply({ginny.a,ginny.a},root,{},go,get,{}).ok && calls==0 && list(root)==before);
    CHECK(!apply({ginny.a},root+"/missing",{},go,get,{}).ok && calls==0);
#ifndef Q_OS_WIN
    QTemporaryDir links;
    const auto linkedRoot=temp(links)+"/link";
    CHECK(QFile::link(root,linkedRoot));
    CHECK(!apply({ginny.a},linkedRoot,{},go,get,{}).ok && calls==0);
    CHECK(QFile::link(temp(links),package));
    CHECK(!apply({ginny.a},root,{},go,get,{}).ok && calls==0);
    CHECK(QFile::remove(package));
#endif
    // A bad second download must not leave the first one installed.
    auto broken=nessie.a;broken.digest.fill('1');
    CHECK(!apply({ginny.a,broken},root,{},go,get,{}).ok && calls==2 && list(root)==before);
    Stop cancelling=false;
    auto stopAt=[&](int threshold) {
        return [&,threshold](const QString&,int n) {
            if(n>=threshold)cancelling=true;
        };
    };
    for(int point:{0,80,82,95,98}) {
        cancelling=false;
        auto r=apply({ginny.a,nessie.a},root,{},cancelling,get,stopAt(point));
        CHECK(!r.ok && r.cancelled && r.installed.isEmpty() && list(root)==before);
    }
    const auto populate=apply({ginny.a},root,{},go,get,{});
    CHECK(populate.ok && populate.installed==QStringList{"ginny"});
    CHECK(!QFileInfo::exists(root+"/Demo") && !QFileInfo::exists(root+"/Source"));
    CHECK(read(data+"/user.aypreset")=="personal");
    const auto original=read(package+"/manifest.json");
    int previous=calls;
    CHECK(!apply({ginny.a},root,{},go,get,{}).ok && previous==calls);
    // The scanner sees a single usable manifest. Loading the inert fixture
    // would fail: discovery is deliberately not execution authorization.
    ui::Folders folders;
    folders.systemVst3=false;
    CHECK(folders.add(ui::Source::Plugins,root)==ui::FolderResult::Added);
    auto scan=ui::discover(folders,std::make_shared<std::atomic_bool>(false));
    CHECK(scan.entries.size()==1 && scan.entries.first().ayId=="org.ayaori.ginny" &&
          scan.entries.first().available());
    int metadata=0;
    Transport online=[&](const QUrl& endpoint,qint64 max,const Stop&,const Received&) {
        ++metadata;
        if (max!=metadataLimit) throw Problem{"Unexpected ZIP request."};
        if (endpoint.path()=="/repos/Nyan33/ayaori-ginny/releases/latest") return json(next.metadata());
        if (endpoint.path()=="/repos/Nyan33/ayaori/releases/latest") return QByteArray{};
        throw Problem{"Unrequested repository."};
    };
    auto offers=checkReleases(root,platform(),"0.1.0",go,online);
    CHECK(offers.result.ok && offers.result.products.size()==1 && metadata==2);
    CHECK(offers.updates.value("ginny").digest==next.a.digest);
    CHECK(calls==previous);
    // Force a failure *after* replacement of the first bundle.
    const auto adversary=root+"/Nessie.ayplug";
    auto failed=apply({next.a,nessie.a},root,{},go,get,[&](const QString& id,int n){
        if (id=="ginny" && n==98) write(adversary,"foreign");
    });
    CHECK(!failed.ok && failed.installed.isEmpty() && read(package+"/manifest.json")==original);
    CHECK(read(adversary)=="foreign" && QFile::remove(adversary));
    cancelling=false;
    CHECK(apply({next.a},root,{},cancelling,get,stopAt(98)).cancelled);
    CHECK(read(package+"/manifest.json")==original);
    write(package+"/personal.txt","don't erase");
    CHECK(!checkReleases(root,platform(),"0.1.0",go,online).result.products.first().available);
    CHECK(!apply({next.a},root,{},go,get,{}).ok && read(package+"/personal.txt")=="don't erase");
    CHECK(QFile::remove(package+"/personal.txt"));
    CHECK(apply({next.a,nessie.a},root,{},go,get,{}).ok);
    CHECK(read(package+"/manifest.json")==next.files.first().contents);
    CHECK(read(data+"/user.aypreset")=="personal");
    CHECK(list(root).size()==3);
    auto older=ginny.a;older.product.installedVersion="1.2.0";
    CHECK(!apply({older},root,{},go,get,{}).ok);
    auto originalStudio=studioRoot+"/old";
    CHECK(QDir().mkdir(originalStudio));write(originalStudio+"/project.ayaori","unchanged");
    for (bool wrapped : {false,true}) {
        const QString version=wrapped?"0.2.1":"0.2.0";
        Fixture studio("studio",version,platform(),wrapped);
        auto transport=payloads({studio},calls);
        auto install=apply({studio.a},{},studioRoot,go,transport,{});
        CHECK(install.ok && install.installed.isEmpty() &&
              install.studioStaged==studioRoot+"/AyaoriStudio-"+version);
        CHECK(read(originalStudio+"/project.ayaori")=="unchanged");
        auto obsolete=studio.a;obsolete.product.installedVersion="1.0.0";
        auto prior=calls;
        CHECK(!apply({obsolete},{},studioRoot,go,transport,{}).ok && prior==calls);
        CHECK(!apply({studio.a},{},studioRoot,go,transport,{}).ok);
        studio.files[1].contents="{}";studio.pack();invalid(studio);
    }
    qInfo()<<"Transaction checks passed, cumulative:"<<assertions;
}
void testService(QCoreApplication& app) {
    Service service;
    QTemporaryDir folder;
    auto root=temp(folder);
    const auto owner=app.thread();
    std::atomic_int calls=0;
    fake=[&](const QUrl&,qint64,const Stop& stop,const Received&) {
        ++calls;
        if (QThread::currentThread()==owner) throw Problem{"Not on a worker."};
        while(!stop.load()) QThread::msleep(1);
        checkpoint(stop);
        return QByteArray();
    };
    QEventLoop loop;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog,&QTimer::timeout,&loop,&QEventLoop::quit);
    Result result;
    int completions=0;
    bool correctThread=true;
    auto done=[&](Result r){
        correctThread&=QThread::currentThread()==owner;
        result=r;
        ++completions;
        loop.quit();
    };
    auto wait=[&] {
        const int before=completions;
        watchdog.start(8000);
        loop.exec();
        watchdog.stop();
        CHECK(correctThread && !service.busy() && completions==before+1);
    };
    CHECK(!service.check(true,root,{}));
    CHECK(service.check(false,root,done));wait();
    CHECK(result.ok && result.products.empty() && calls==0);
    CHECK(service.install({},root,done));wait();
    CHECK(result.ok && result.installed.empty() && calls==0 && list(root).empty());
    QStringList unavailable{"studio","arbitrary-URL"};
    if (!bundled(platform()).value("kinu").product.available) unavailable.append("kinu");
    for(const auto& id:unavailable) {
        CHECK(service.install({id},root,done));wait();
        CHECK(!result.ok && calls==0 && list(root).empty());
    }
    CHECK(service.install({"ginny"},root,done) && service.busy());
    CHECK(!service.check(true,root,done) && !service.install({"nessie"},root,done));
    QTimer abort;
    QObject::connect(&abort,&QTimer::timeout,&service,[&]{if(calls>0)service.cancel();});
    abort.start(5);
    wait();
    abort.stop();
    CHECK(!result.ok && result.cancelled && list(root).empty());
    Fixture fx("ginny","1.1.0");
    int localCalls=0;
    CHECK(apply({fx.a},root,{},Stop{false},payloads({fx},localCalls),{}).ok);
    Fixture next("ginny","1.2.0");
    int apiRequests=0,downloads=0;
    fake=[&](const QUrl& url,qint64 limit,const Stop&,const Received& received) {
        if (limit==metadataLimit) {
            ++apiRequests;
            if (url.path().contains("ayaori-ginny/")) return json(next.metadata());
            return QByteArray{};
        }
        ++downloads;
        if(url!=next.a.url() || limit!=next.zip.size())throw Problem{"Wrong offer."};
        if(received) received(limit);
        return next.zip;
    };
    CHECK(service.check(true,root,done));wait();
    CHECK(result.ok && result.products.size()==1 && apiRequests==2 && downloads==0);
    CHECK(service.install({"ginny"},root+"/other",done));wait();
    CHECK(!result.ok && !downloads);
    QList<int> percentages;
    CHECK(service.install({"ginny"},root,done,[&](QString id,int n) {
        correctThread&=QThread::currentThread()==owner && id=="ginny";
        percentages.append(n);
    }));wait();
    CHECK(result.ok && result.installed==QStringList{"ginny"} && downloads==1 && apiRequests==2);
    CHECK(!percentages.empty() && percentages.first()==0 && percentages.last()==100 &&
          std::is_sorted(percentages.begin(),percentages.end()));
    CHECK(read(root+"/Ginny.ayplug/manifest.json")==next.files.first().contents);
    service.clearOffers();
    fake={};
    qInfo()<<"Service checks passed, cumulative:"<<assertions;
}
void releases(const QString& dir) {
    int count=0;
    for(QString target : {"windows-x86_64","linux-x86_64"}) {
        QTemporaryDir folder;
        const auto root=temp(folder);
        QList<Asset> batch;
        for(const auto& asset : bundled(target)) if(asset.product.available) batch.append(asset);
        auto local=[&](const QUrl& uri,qint64,const Stop&,const Received&) {
            return read(QDir(dir).filePath(uri.fileName()));
        };
        auto result=apply(batch,root,{},Stop{false},local,{});
        if(!result.ok)qWarning()<<result.message;
        CHECK(result.ok && result.installed.size()==batch.size());
        for (const auto& a:batch) {
            const auto directory=root+"/"+a.spec.bundle();
            verifyBundle(a,directory);
            if (a.spec.id=="kinu"){
                CHECK(QDir(directory+"/Presets").entryList({"*.aypreset"},QDir::Files).size()==108);
                CHECK(QDir(directory+"/media").entryList({"*.bin"},QDir::Files).size()==108);
            }
            // Simulate manually extracted releases from before the wizard:
            // accept a byte-exact distributed tree, not a local modification.
            CHECK(QFile::remove(directory+"/.ayaori-install.json"));
            if (a.spec.id!="neptunia") {
                Fixture newer(a.spec.id,"1.2.0",target);
                auto check=[&] {
                    return checkReleases(root,target,"0.1.0",Stop{false},
                        [&](const QUrl& endpoint,qint64,const Stop&,const Received&) {
                            return endpoint.path()=="/repos/"+a.spec.repo()+"/releases/latest" ?
                                   json(newer.metadata()) : QByteArray();
                        });
                };
                CHECK(check().updates.value(a.spec.id).product.available);
                write(directory+"/personal.aypreset","my preset");
                CHECK(!check().updates.value(a.spec.id).product.available);
            }
            qInfo().noquote()<<"Verified"<<a.spec.filename(target,a.product.version);
            ++count;
        }
        if(target==platform()) {
            ui::Folders folders;folders.systemVst3=false;
            CHECK(folders.add(ui::Source::Plugins,root)==ui::FolderResult::Added);
            auto scan=ui::discover(folders,std::make_shared<std::atomic_bool>(false));
            CHECK(scan.entries.size()==batch.size());
            for(const auto& e:scan.entries) CHECK(e.available() && !e.ayId.isEmpty());
            qInfo()<<"Native scanner recognized"<<scan.entries.size()<<"without loading code";
        }
    }
    qInfo()<<"Release packages:"<<count;
}

void verifyAdagioRelease(const QString& path,const QString& target) {
    CHECK(target=="windows-x86_64" || target=="linux-x86_64");
    const auto adagio=bundled(target).value("adagio");
    CHECK(QFileInfo(path).fileName()==adagio.url().fileName());
    QTemporaryDir root;
    CHECK(root.isValid() && adagio.product.available);
    int reads=0;
    auto result=apply({adagio},root.path(),{},Stop{false},[&](const QUrl& uri,qint64 cap,const Stop&,const Received&) {
        CHECK(uri==adagio.url() && cap>=adagio.product.bytes);
        ++reads;return read(path);
    },{});
    if(!result.ok)qWarning()<<result.message;
    CHECK(result.ok && result.installed==QStringList{"adagio"} && reads==1);
    const auto installed=root.filePath(adagio.spec.bundle());
    verifyBundle(adagio,installed);
    CHECK(QDir(installed+"/Presets").entryList({"*.aypreset"},QDir::Files).size()==6);
    CHECK(QFileInfo::exists(installed+"/.ayaori-install.json"));
    CHECK(QFileInfo::exists(installed+"/editor.json"));
    if (target==platform()) {
        ui::Folders folders;folders.systemVst3=false;
        CHECK(folders.add(ui::Source::Plugins,root.path())==ui::FolderResult::Added);
        const auto catalog=ui::discover(folders,std::make_shared<std::atomic_bool>(false));
        CHECK(catalog.entries.size()==1 && catalog.entries[0].available() &&
              catalog.entries[0].ayId=="org.ayaori.adagio");
        qInfo().noquote()<<"Adagio"<<target<<": installed, native discovery, editor and six presets";
    } else {
        qInfo().noquote()<<"Adagio"<<target<<": verified and installed ZIP, editor and six presets (cross-target; no execution)";
    }
}

void verifyAdagioUpgrade(const QString& oldPath,const QString& newPath) {
    const QString target="linux-x86_64";
    QTemporaryDir root;
    CHECK(root.isValid());
    const auto next=bundled(target).value("adagio");
    auto old=next;
    old.product.version="1.0.0";
    const auto source=read(oldPath);
    old.product.bytes=source.size();
    old.digest=hash(source);
    CHECK(QFileInfo(oldPath).fileName()==old.url().fileName());
    CHECK(QFileInfo(newPath).fileName()==next.url().fileName());
    const auto dir=root.filePath(old.spec.bundle());
    CHECK(QDir().mkdir(dir));
    extract(old,source,dir,Stop{false}); // Manual ZIP extraction: no updater receipt.
    CHECK(!QFileInfo::exists(dir+"/.ayaori-install.json"));
    Fixture metadata("adagio","1.0.1",target);
    auto info=metadata.metadata();
    auto asset=info["assets"].toArray().first().toObject();
    asset["size"]=next.product.bytes;
    asset["digest"]="sha256:"+QString::fromLatin1(next.digest);
    info["assets"]=QJsonArray{asset};
    auto check=[&] {
        return checkReleases(root.path(),target,"1.0.4",Stop{false},
            [&](const QUrl& endpoint,qint64,const Stop&,const Received&) {
                return endpoint.path()=="/repos/"+next.spec.repo()+"/releases/latest" ?
                       json(info) : QByteArray();
            });
    };
    const auto genuine=check().updates.value("adagio");
    CHECK(genuine.product.available && genuine.product.installedVersion=="1.0.0");
    write(dir+"/my-custom-preset.aypreset","please keep");
    CHECK(!check().updates.value("adagio").product.available);
    CHECK(QFile::remove(dir+"/my-custom-preset.aypreset"));
    const auto module=QJsonDocument::fromJson(read(dir+"/manifest.json")).object()["module"].toString();
    CHECK(module=="Adagio.so");
    QFile bin(dir+"/"+module);
    CHECK(bin.open(QIODevice::ReadWrite) && bin.size()>1);
    const auto offset=bin.size()-1;
    CHECK(bin.seek(offset));
    const auto byte=bin.read(1);
    CHECK(byte.size()==1 && bin.seek(offset) &&
          bin.putChar(static_cast<char>(byte.at(0)^1)) && bin.flush());
    CHECK(!check().updates.value("adagio").product.available);
    int untrustedFetches=0;
    CHECK(!apply({genuine},root.path(),{},Stop{false},
        [&](const QUrl&,qint64,const Stop&,const Received&) {
            ++untrustedFetches;return QByteArray();
        },{}).ok && untrustedFetches==0);
    CHECK(bin.seek(offset) && bin.putChar(byte.at(0)) && bin.flush());
    bin.close();
    const auto result=apply({genuine},root.path(),{},Stop{false},
        [&](const QUrl& uri,qint64 cap,const Stop&,const Received&) {
            CHECK(uri==next.url() && cap>=next.product.bytes);
            return read(newPath);
        },{});
    if(!result.ok)qWarning()<<result.message;
    CHECK(result.ok && result.installed==QStringList{"adagio"});
    verifyBundle(next,dir);
    CHECK(QFileInfo::exists(dir+"/.ayaori-install.json"));
    qInfo().noquote()<<"Adagio: recognized and upgraded manually installed official 1.0.0; refused modified bundle";
}

void verifyBlancForgeRelease(const QString& path,const QString& target) {
    CHECK(target=="windows-x86_64" || target=="linux-x86_64");
    const auto forge=bundled(target).value("blanc-forge");
    QTemporaryDir root;
    CHECK(root.isValid() && forge.product.available);
    int reads=0;
    auto result=apply({forge},root.path(),{},Stop{false},[&](const QUrl& uri,qint64 cap,const Stop&,const Received&) {
        CHECK(uri==forge.url() && cap>=forge.product.bytes);
        ++reads;return read(path);
    },{});
    if(!result.ok)qWarning()<<result.message;
    CHECK(result.ok && result.installed==QStringList{"blanc-forge"} && reads==1);
    const auto installed=root.filePath(forge.spec.bundle());
    verifyBundle(forge,installed);
    CHECK(QDir(installed+"/Presets").entryList({"*.aypreset"},QDir::Files).size()==9);
    CHECK(QFileInfo::exists(installed+"/editor.json"));
    CHECK(QFileInfo::exists(installed+"/.ayaori-install.json"));
    if (target==platform()) {
        ui::Folders folders;folders.systemVst3=false;
        CHECK(folders.add(ui::Source::Plugins,root.path())==ui::FolderResult::Added);
        const auto catalog=ui::discover(folders,std::make_shared<std::atomic_bool>(false));
        CHECK(catalog.entries.size()==1 && catalog.entries[0].available() &&
              catalog.entries[0].ayId=="org.ayaori.blanc-forge");
        qInfo().noquote()<<"Blanc Forge"<<target<<": installed, native discovery, editor and nine presets";
    } else {
        qInfo().noquote()<<"Blanc Forge"<<target<<": verified and installed ZIP, editor and nine presets (cross-target; no execution)";
    }
}

void verifyVesperVeilRelease(const QString& path,const QString& target) {
    CHECK(target=="windows-x86_64" || target=="linux-x86_64");
    const auto choir=bundled(target).value("vesper-veil");
    QTemporaryDir root;
    CHECK(root.isValid() && choir.product.available);
    int reads=0;
    auto result=apply({choir},root.path(),{},Stop{false},[&](const QUrl& uri,qint64 cap,const Stop&,const Received&) {
        CHECK(uri==choir.url() && cap>=choir.product.bytes);
        ++reads;return read(path);
    },{});
    if(!result.ok)qWarning()<<result.message;
    CHECK(result.ok && result.installed==QStringList{"vesper-veil"} && reads==1);
    const auto installed=root.filePath(choir.spec.bundle());
    verifyBundle(choir,installed);
    CHECK(QDir(installed+"/Presets").entryList({"*.aypreset"},QDir::Files).size()==16);
    CHECK(QFileInfo::exists(installed+"/editor.json"));
    CHECK(QFileInfo::exists(installed+"/.ayaori-install.json"));
    if (target==platform()) {
        ui::Folders folders;folders.systemVst3=false;
        CHECK(folders.add(ui::Source::Plugins,root.path())==ui::FolderResult::Added);
        const auto catalog=ui::discover(folders,std::make_shared<std::atomic_bool>(false));
        CHECK(catalog.entries.size()==1 && catalog.entries[0].available() &&
              catalog.entries[0].ayId=="org.ayaori.vesperveil");
        qInfo().noquote()<<"Vesper Veil"<<target<<": installed, native discovery, editor and sixteen presets";
    } else {
        qInfo().noquote()<<"Vesper Veil"<<target<<": verified and installed ZIP, editor and sixteen presets (cross-target; no execution)";
    }
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try {
        if ((app.arguments().size()==3 || app.arguments().size()==4) && app.arguments().at(1)=="--verify-adagio") {
            const auto target=app.arguments().size()==4?app.arguments().at(3):platform();
            verifyAdagioRelease(app.arguments().at(2),target);
        } else if (app.arguments().size()==4 && app.arguments().at(1)=="--verify-adagio-upgrade") {
            verifyAdagioUpgrade(app.arguments().at(2),app.arguments().at(3));
        } else if ((app.arguments().size()==3 || app.arguments().size()==4) && app.arguments().at(1)=="--verify-blanc-forge") {
            const auto target=app.arguments().size()==4?app.arguments().at(3):platform();
            verifyBlancForgeRelease(app.arguments().at(2),target);
        } else if ((app.arguments().size()==3 || app.arguments().size()==4) && app.arguments().at(1)=="--verify-vesper-veil") {
            const auto target=app.arguments().size()==4?app.arguments().at(3):platform();
            verifyVesperVeilRelease(app.arguments().at(2),target);
        } else if (app.arguments().size()==3 && app.arguments().at(1)=="--verify-directory") {
            releases(app.arguments().at(2));
        } else if (platform()=="linux-x86_64" || platform()=="windows-x86_64") {
            testArchive();
            testCatalog();
            testTransactions();
            testService(app);
        } else {
            for(const auto& product:Service::catalog())CHECK(!product.available);
        }
        qInfo()<<"PASS:"<<assertions<<"checks";
        return 0;
    } catch (const Problem& e) {qCritical()<<e.message;}
      catch (const std::exception& e){qCritical()<<e.what();}
    return 1;
}
