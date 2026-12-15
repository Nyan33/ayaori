// SPDX-License-Identifier: GPL-3.0-only
#include "update_internal.hpp"
#include "../third_party/ayplug/catalog.hpp"
#include "../third_party/ayplug/include/ayaori/aypreset.hpp"
#include "../third_party/puff/puff.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <mutex>

namespace ui::updates::detail {
namespace {
struct Entry {
    QString name;
    qsizetype start=0, data=0, compressed=0, size=0;
    quint32 crc=0;
    quint16 method=0;
    bool directory=false;
};
constexpr auto invalidZip="Invalid or unsupported release ZIP.";
constexpr auto badPath="The ZIP contains an unsafe or conflicting path.";
constexpr auto badPackage="The package does not match this product, version or platform.";
constexpr auto invalidFile="A release file failed validation.";
constexpr auto maxEntries=4096;

quint32 crc32(QByteArrayView bytes) {
    static constexpr auto table=[] {
        std::array<quint32,256> result{};
        for (quint32 i=0; i<256; ++i) {
            auto c=i;
            for (int bit=0; bit<8; ++bit) c=(c>>1)^((c&1)?0xedb88320u:0);
            result[i]=c;
        }
        return result;
    }();
    quint32 crc=~quint32(0);
    for (unsigned char c : bytes) crc=(crc>>8)^table[(crc^c)&255];
    return ~crc;
}
quint16 word(const QByteArray& b, qsizetype pos) {
    require(pos>=0 && pos<=b.size()-2,invalidZip);
    return qFromLittleEndian<quint16>(b.constData()+pos);
}
quint32 dword(const QByteArray& b, qsizetype pos) {
    require(pos>=0 && pos<=b.size()-4,invalidZip);
    return qFromLittleEndian<quint32>(b.constData()+pos);
}
QStringList components(const QString& name) {
    // Official packages use portable printable names. Reject ADS, aliased
    // Win32 device names, short-name aliases, NT path tricks and hidden paths.
    static const QRegularExpression allowed(R"(\A[A-Za-z0-9_+@()&-][A-Za-z0-9_+@()&. -]{0,119}\z)");
    static const QRegularExpression device(R"(\A(CON|PRN|AUX|NUL|COM[0-9]|LPT[0-9])\z)");
    auto parts=name.split('/');
    require(name.size()<=192 && parts.size()<=16,badPath);
    for (const auto& part : parts) {
        const auto stem=part.section('.',0,0).trimmed().toUpper();
        const bool sourceMetadata=name.startsWith("Source/") &&
                                  (part==".github" || part==".gitignore" || part==".gitattributes");
        require((sourceMetadata || allowed.match(part).hasMatch()) &&
                !part.endsWith(' ') && !part.endsWith('.') &&
                !device.match(stem).hasMatch(),badPath);
    }
    return parts;
}
struct Names {
    QMap<QString,QString> directories;
    QSet<QString> entries;
    QSet<QString> files;
    void add(const QString& name, bool directory) {
        auto parts=components(name);
        QString path;
        for (int i=0; i<parts.size(); ++i) {
            path+=(i?"/":"")+parts.at(i);
            const auto key=path.toLower();
            require(!files.contains(key),badPath);
            if (i+1<parts.size() || directory) {
                require(directories.value(key,path)==path,badPath);
                directories.insert(key,path);
            } else {
                require(!directories.contains(key),badPath);
                files.insert(key);
            }
            if (i+1==parts.size()) {
                require(!entries.contains(key),badPath);
                entries.insert(key);
            }
        }
    }
};
QList<Entry> parseZip(const QByteArray& b, bool studio, const Stop& stop) {
    // Deliberately small release profile: single-disk ZIP32, no comments,
    // descriptors, encryption, auxiliary encodings, prepended data or extras.
    const qsizetype end=b.size()-22;
    require(end>=0 && dword(b,end)==0x06054b50 && dword(b,end+4)==0 &&
            word(b,end+8)==word(b,end+10) && word(b,end+20)==0,invalidZip);
    const int count=word(b,end+10);
    const qsizetype central=dword(b,end+16);
    require(count>0 && count<=maxEntries && central<=end &&
            dword(b,end+12)==end-central,invalidZip);
    qsizetype cursor=central;
    qint64 expanded=0;
    Names names;
    QList<Entry> result;
    for (int i=0; i<count; ++i) {
        checkpoint(stop);
        require(cursor<=end-46 && dword(b,cursor)==0x02014b50,invalidZip);
        const auto flags=word(b,cursor+8);
        const auto length=word(b,cursor+28);
        const auto attrs=dword(b,cursor+38);
        const auto mode=attrs>>16;
        const auto type=mode&0170000;
        Entry e;
        e.start=dword(b,cursor+42);
        e.method=word(b,cursor+10);
        e.crc=dword(b,cursor+16);
        e.compressed=dword(b,cursor+20);
        e.size=dword(b,cursor+24);
        require((flags==0 || flags==0x800) && (e.method==0 || e.method==8) &&
                length>0 && length<=193 && cursor+46+length<=end &&
                word(b,cursor+30)==0 && word(b,cursor+32)==0 && word(b,cursor+34)==0 &&
                !(attrs & 0x0400) && !(mode & 07000),invalidZip);
        const auto raw=b.mid(cursor+46,length);
        e.directory=raw.endsWith('/');
        e.name=QString::fromLatin1(raw.constData(),length-(e.directory?1:0));
        names.add(e.name,e.directory);
        require((type==0 || type==(e.directory?0040000:0100000)) &&
                (e.directory || !(attrs&0x10)) && (!e.directory || e.size==0),badPath);
        expanded+=e.size;
        require(expanded<=(studio?512:128)*MiB && e.size<=(studio?128:48)*MiB &&
                e.size<=256*e.compressed+4096 && (e.method!=0 || e.compressed==e.size) &&
                (e.method!=8 || e.compressed>0),"Archive expansion exceeds safe limits.");
        const auto local=e.start;
        e.data=local+30+length;
        require(e.data<=central && e.compressed<=central-e.data &&
                dword(b,local)==0x04034b50 && word(b,local+6)==flags &&
                word(b,local+8)==e.method && dword(b,local+14)==e.crc &&
                dword(b,local+18)==e.compressed && dword(b,local+22)==e.size &&
                word(b,local+26)==length && word(b,local+28)==0 &&
                b.mid(local+30,length)==raw,invalidZip);
        result.append(e);
        cursor+=46+length;
    }
    require(cursor==end,invalidZip);
    std::sort(result.begin(),result.end(),[](const auto& a, const auto& b){return a.start<b.start;});
    qsizetype next=0;
    for (const auto& e : result) {
        require(e.start==next,invalidZip);
        next=e.data+e.compressed;
    }
    require(next==central,invalidZip);
    return result;
}
QByteArray decode(const QByteArray& b,const Entry& entry) {
    QByteArray data;
    if (entry.method==0) {
        data=b.mid(entry.data,entry.size);
    } else {
        data.resize(entry.size+1);
        auto output=static_cast<unsigned long>(entry.size);
        auto input=static_cast<unsigned long>(entry.compressed);
        // puff.c lazily initializes its fixed tables. Never race that write.
        static std::mutex inflater;
        std::lock_guard lock(inflater);
        int status=puff(reinterpret_cast<unsigned char*>(data.data()),&output,
                        reinterpret_cast<const unsigned char*>(b.constData()+entry.data),&input);
        require(status==0 && qsizetype(output)==entry.size && qsizetype(input)==entry.compressed,invalidZip);
        data.resize(entry.size);
    }
    require(crc32(data)==entry.crc,invalidFile);
    return data;
}
QByteArray readFile(const QString& dir, const QString& name, qint64 limit=4096) {
    auto path=dir;
    for (const auto& part : components(name)) {
        path+="/"+part;
        require(!linked(path),badPath);
    }
    QFile file(path);
    require(QFileInfo(path).isFile() && file.open(QIODevice::ReadOnly) &&
            file.size()>0 && file.size()<=limit,invalidFile);
    const auto data=file.read(limit+1);
    require(data.size()==file.size() && data.size()<=limit,invalidFile);
    return data;
}
void verifyFile(const QString& dir, const QString& name, const QString& digest,
                const QString& target={}) {
    const auto data=readFile(dir,name,128*MiB);
    require(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex()==digest.toLatin1(),invalidFile);
    if (target.isEmpty()) return;
    if (target=="windows-x86_64") {
        require(data.startsWith("MZ") && data.size()>=64,badPackage);
        const qsizetype pe=dword(data,60);
        require(pe>=64 && pe<=data.size()-26 && dword(data,pe)==0x00004550 &&
                word(data,pe+4)==0x8664 && word(data,pe+24)==0x20b &&
                bool(word(data,pe+22)&0x2000)==name.endsWith(".dll"),badPackage);
    } else {
        require(target=="linux-x86_64" && data.size()>=64 && data.startsWith("\177ELF") &&
                data.at(4)==2 && data.at(5)==1 && word(data,18)==62 &&
                (word(data,16)==3 || (!name.endsWith(".so") && word(data,16)==2)),badPackage);
    }
}
void verifyKinuFactory(const QString& dir) {
    // The Studio editor's factory picker needs every complete preset and
    // bank within the installed bundle; siblings in a ZIP are not installed.
    constexpr auto damaged="Kinu has a missing or invalid factory preset or bank.";
    const auto flags=QDir::NoDotAndDotDot|QDir::AllEntries|QDir::Hidden|QDir::System;
    const auto list=[&](const QString& name){
        const auto path=dir+"/"+name;
        require(QFileInfo(path).isDir() && !linked(path),damaged);
        return QDir(path).entryList(flags);
    };
    const auto presets=list("Presets");
    require(!presets.isEmpty() && presets.size()<=maxEntries,damaged);
    QSet<QString> matched;
    for(const auto& leaf:presets){
        require(leaf.endsWith(".aypreset"),damaged);
        const auto payload=readFile(dir,"Presets/"+leaf,ayaori::preset::max_bytes);
        ayaori::preset::Media media;
        try {
            media=ayaori::preset::required_media({reinterpret_cast<const uint8_t*>(payload.constData()),
                                                 size_t(payload.size())},"org.ayaori.kinu");
        } catch(const std::invalid_argument&) {
            throw Problem{damaged};
        }
        require(media.kind=="kinu",damaged);
        const auto digest=QByteArray::fromStdString(media.sha256);
        const auto bank=QString::fromLatin1(digest)+".bin";
        if (!matched.contains(bank)) {
            const auto body=readFile(dir,"media/"+bank,16*MiB);
            require(QCryptographicHash::hash(body,QCryptographicHash::Sha256).toHex()==digest,damaged);
            matched.insert(bank);
        }
    }
    const auto banks=list("media");
    require(QSet<QString>(banks.begin(),banks.end())==matched,damaged);
}
}
void verifyBundle(const Asset& asset,const QString& dir) {
    const auto& spec=asset.spec;
    const auto& target=asset.target;
    if (spec.studio()) {
        const auto manifest=QJsonDocument::fromJson(readFile(dir,"release.json")).object();
        require(manifest["format"].toString()=="ayaori-studio" &&
                manifest["version"].toString()==asset.product.version &&
                manifest["target"].toString()==target,badPackage);
        QString exe=target=="windows-x86_64"?"AyaoriStudio.exe":"AyaoriStudio";
        verifyFile(dir,exe,manifest["sha256"].toString(),target);
        return;
    }
    const auto data=readFile(dir,"manifest.json");
    const auto parsed=ayaori::sdk::parse({data.constData(),size_t(data.size())},target.toStdString());
    const auto& m=parsed.meta;
    const auto suffix=target=="windows-x86_64"?".dll":".so";
    require(parsed.status==ayaori::sdk::Status::ok && m.abi==2 &&
            m.id==spec.pluginId.toStdString() && m.version==asset.product.version.toStdString() &&
            m.vendor=="Ayaori" && m.midi && m.module==(spec.stem+suffix).toStdString() &&
            ((spec.id=="neptunia" && m.role=="effect" && m.version=="1.0.0") ||
             (spec.id!="neptunia" && m.role=="instrument")),badPackage);
    verifyFile(dir,spec.stem+suffix,QString::fromStdString(m.sha256),target);
    if (spec.id=="neptunia") return;
    if (spec.id=="kinu") {
        verifyKinuFactory(dir);
        // Only Kinu uses the Studio-hosted editor without a companion.
        // If a future archive provides one, verify it like any other editor.
        const auto editorPath=dir+"/editor.json";
        if (!linked(editorPath) && !QFileInfo::exists(editorPath)) return;
    }
    const auto editor=QJsonDocument::fromJson(readFile(dir,"editor.json")).object();
    const auto module=editor["module"].toString();
    require(editor["format"].toString()=="ayeditor" && editor["abi"].toInt()==1 &&
            editor["id"].toString()==spec.pluginId && editor["backend"].toString()=="qt6-widgets" &&
            editor["processorSha256"].toString()==QString::fromStdString(m.sha256) &&
            !module.contains('/') && module.endsWith(suffix) && module!=spec.stem+suffix,badPackage);
    verifyFile(dir,module,editor["sha256"].toString(),target);
    if (editor.contains("asset") || editor.contains("assetSha256")) {
        const auto model=editor["asset"].toString();
        require(model.startsWith("resources/") && model.endsWith(".glb"),badPackage);
        verifyFile(dir,model,editor["assetSha256"].toString());
    }
}
void extract(const Asset& asset, const QByteArray& zip, const QString& output, const Stop& stop) {
    checkpoint(stop);
    require(asset.product.available && zip.size()==asset.product.bytes &&
            zip.size()<=(asset.spec.studio()?192:64)*MiB &&
            QCryptographicHash::hash(zip,QCryptographicHash::Sha256).toHex()==asset.digest,
            "The release size or SHA-256 changed. Nothing was installed.");
    const auto entries=parseZip(zip,asset.spec.studio(),stop);
    const auto prefix=asset.spec.studio()?asset.spec.stem:asset.spec.bundle();
    const bool flatStudio=asset.spec.studio() &&
        std::any_of(entries.cbegin(),entries.cend(),[](const auto& e){return e.name=="release.json";});
    require(QFileInfo(output).isDir() && !linked(output),badPath);
    for (const auto& e : entries) {
        checkpoint(stop);
        if (e.directory) continue;
        // Never install Source/, Demo/, sibling DLLs or scripts next to the
        // bundle. Reject a second product or counterfeit case-only spelling.
        if (!flatStudio && !e.name.startsWith(prefix+"/")) {
            require(!asset.spec.studio() && !e.name.contains(".ayplug/",Qt::CaseInsensitive) &&
                    !e.name.startsWith(prefix+"/",Qt::CaseInsensitive),badPath);
            continue;
        }
        const auto relative=flatStudio ? e.name : e.name.mid(prefix.size()+1);
        require(!relative.contains(".ayplug/",Qt::CaseInsensitive) &&
                !relative.contains(".vst3/",Qt::CaseInsensitive),badPath);
        const auto bytes=decode(zip,e);
        auto parts=components(relative);
        const auto filename=parts.takeLast();
        QString dir=output;
        for (const auto& part : parts) {
            dir+="/"+part;
            require(!linked(dir) && (QFileInfo(dir).isDir() || QDir().mkdir(dir)),badPath);
        }
        checkpoint(stop);
        QFile file(dir+"/"+filename);
        require(!linked(file.fileName()) && file.open(QIODevice::NewOnly|QIODevice::WriteOnly) &&
                file.write(bytes)==bytes.size() && file.flush(),"Could not write a new release file.");
        if (asset.spec.studio() && asset.target=="linux-x86_64" &&
            (relative=="AyaoriStudio" || relative=="ayaori-vst3-worker"))
            require(file.setPermissions(file.permissions()|QFileDevice::ExeOwner),invalidFile);
    }
    checkpoint(stop);
    verifyBundle(asset,output);
}
} // namespace ui::updates::detail
