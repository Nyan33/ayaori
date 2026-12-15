// SPDX-License-Identifier: GPL-3.0-only
#include "library.hpp"
#include "../third_party/ayplug/catalog.hpp"
#include "discovery_vst3.hpp"
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <array>

namespace ui {
namespace {
constexpr int fileLimit=120000, resultLimit=12000, depthLimit=24;
bool linked(const QFileInfo& f){
    return f.isSymLink() || f.isJunction();
}
bool regular(const QFileInfo& f){
    return !linked(f) && f.isFile() && f.isReadable();
}
QString safeText(QString raw){
    for(auto& c:raw)if(!c.isPrint())c=QChar(' ');
    return raw.simplified().left(160);
}
QString riffStatus(const QFileInfo& file,bool bank){
    if(!regular(file))return "Not a readable regular file";
    QFile input(file.absoluteFilePath());
    if(!input.open(QIODevice::ReadOnly))return "File is unavailable";
    const auto head=input.read(12);
    if(head.size()!=12 || head.left(4)!="RIFF" || head.mid(8,4)!=(bank?"sfbk":"WAVE"))
        return bank?"Invalid SoundFont header":"Invalid WAV header";
    const auto declared=qint64(qFromLittleEndian<quint32>(head.constData()+4))+8;
    if(declared<24 || declared>file.size())return "Truncated audio file";
    return {};
}
void readPackage(Entry& e,const QFileInfo& bundle){
    // Describe the untrusted manifest only. Existence is not authorization:
    // this worker never opens, links or asks the operating system to probe a module.
    e.category="AYPLUG";
    e.reason="Invalid AYPLUG manifest";
    if(!bundle.isDir())return;
    const QDir root(bundle.absoluteFilePath());
    QFileInfo file(root.filePath("manifest.json"));
    if(!regular(file) || file.size()>4096)return;
    QFile source(file.absoluteFilePath());
    if(!source.open(QIODevice::ReadOnly))return;
    const auto bytes=source.read(4097);
    if(bytes.size()>4096)return;
    const auto obj=QJsonDocument::fromJson(bytes).object();
    const auto module=obj.value("module").toString();
    const auto role=obj.value("role").toString();
    const auto target=obj.value("target").toString();
    const bool instrument=role=="instrument";
    static const QRegularExpression id(R"(^[a-z0-9][a-z0-9-]*(\.[a-z0-9][a-z0-9-]*)+\z)");
    static const QRegularExpression name(R"(^[a-zA-Z0-9_-]+\.(so|dll)\z)");
    static const QRegularExpression version(R"(^[0-9]+\.[0-9]+\.[0-9]+\z)");
    static const QRegularExpression hash(R"(^[a-fA-F0-9]{64}\z)");
    static const QStringList targets{"linux-x86_64","linux-arm64","windows-x86_64","android-arm64"};
    if(obj.value("format").toString()!="ayplug" || obj.value("abi").toInt()!=2 ||
       !id.match(obj.value("id").toString()).hasMatch() ||
       !version.match(obj.value("version").toString()).hasMatch() ||
       !hash.match(obj.value("sha256").toString()).hasMatch() ||
       !name.match(module).hasMatch() || !targets.contains(target) ||
       module.section('.',0,0)!=bundle.completeBaseName() ||
       module.endsWith(".dll")!=target.startsWith("windows-") ||
       (role!="effect" && !instrument) || !obj.value("midi").isBool() ||
       obj.value("inputs").toInt(-1)!=(instrument?0:2) || obj.value("outputs").toInt()!=2)return;
    QString title=safeText(obj.value("name").toString()),vendor=safeText(obj.value("vendor").toString());
    if(title.isEmpty() || vendor.isEmpty())return;
    e.role=instrument?Role::Instrument:Role::Effect;
    e.name=title;
    e.detail=vendor+"  ·  "+target;
    if(!regular(QFileInfo(root.filePath(module)))){
        e.reason="Missing or inaccessible AYPLUG module";return;
    }
    const auto found=ayaori::sdk::parse({bytes.constData(),size_t(bytes.size())});
    if(found.status!=ayaori::sdk::Status::ok){
        e.reason=QString::fromStdString(std::string(ayaori::sdk::reason(found.status)));return;
    }
    const bool neptunia=!instrument && found.meta.id=="org.ayaori.neptunia" &&
                         found.meta.version=="1.0.0";
    if(!found.meta.midi || (!instrument && !neptunia)){
        e.reason="Unsupported AyPlug processor profile";return;
    }
    e.ayId=QString::fromStdString(found.meta.id);
    e.ayPin=QString::fromStdString(found.meta.sha256);
    e.device=Device::Ayplug;
    e.reason.clear();
}
// User content is neither a plug-in nor a directory to traverse for one.
// Keep numbers of patches and auxiliary files out of the scan budget.
bool portableData(const QString& name){
    return name.endsWith(".ayplug.data",Qt::CaseInsensitive) ||
           name.compare("Ayaori.data",Qt::CaseInsensitive)==0;
}
bool pluginBundle(const QString& ext){
    static const QStringList types{"vst3","clap","lv2","component","vst","aaxplugin","ayplug"};
    return types.contains(ext);
}
bool describe(Entry& e,const QFileInfo& f,Source source,const QString& ext){
    const auto folder=f.isDir();
    const auto stem=safeText(f.completeBaseName());
    e.name=stem.isEmpty()?safeText(f.fileName()):stem;
    e.location=QDir::cleanPath(f.absoluteFilePath());
    e.key="file:"+Folders::identity(e.location);
    e.detail=safeText(f.dir().dirName());
    if(!folder && (ext=="sf2" || (source==Source::Samples && ext=="wav"))){
        bool font=ext=="sf2";
        e.device=font?Device::Font:Device::Wave;
        e.role=Role::Sample;
        e.category=font?"SoundFont":"WAV";
        e.reason=riffStatus(f,font);
        return true;
    }
    if(source==Source::Plugins && (pluginBundle(ext) || (!folder && ext=="dll"))){
        if(ext=="ayplug"){readPackage(e,f);return true;}
        if(ext=="vst3")return true;
        e.category=ext=="component"?"Audio Unit":ext.toUpper();
        e.reason=!folder && (!regular(f) || f.size()==0)?"Empty or inaccessible file":
            ext=="dll"?"Unverified library. No VST2 host":
            e.category+" host unavailable in this Studio build";
        return true;
    }
    static const QStringList audio{"aif","aiff","mp3","ogg","flac","m4a","opus"};
    if(!folder && source==Source::Samples && audio.contains(ext)){
        e.role=Role::Sample;
        e.category=ext.toUpper();
        e.reason="Unsupported sample format. Use a WAV file";
        return true;
    }
    return false;
}
}
Scan discover(const Folders& folders,const StopFlag& stop,ScanConfig options){
    Scan result;
    struct Dir {QString path;int depth;};
    int visited=0;
    QSet<QString> files;
    qint64 metadataBudget=16*1024*1024;
    auto collect=[&](const QFileInfo& file,Source source,const QString& ext){
        Entry item;
        if(!describe(item,file,source,ext)||files.contains(item.key))return;
        files.insert(item.key);
        if(ext=="vst3"){
            for(auto& candidate:vst3Candidates(std::move(item),file,options.vstWorker,metadataBudget)){
                if(result.entries.size()>=resultLimit){result.truncated=true;break;}
                result.entries.push_back(std::move(candidate));
            }
        }else result.entries.push_back(std::move(item));
    };
    for(const auto source:{Source::Plugins,Source::Samples}){
        QSet<QString> seen;
        QList<Dir> dirs;
        auto paths=folders.paths(source);
        if(source==Source::Plugins && options.systemLocations && folders.systemVst3){
            for(const auto& path:Folders::vst3Locations())
                if(QFileInfo(path).isDir())paths.append(path);
        }
        for(const auto& path:paths){
            if(stop->load())return {};
            QFileInfo f(path);
            const auto real=f.canonicalFilePath();
            if(real.isEmpty() || !f.isDir() || !f.isReadable()){
                result.warnings.push_back("Folder unavailable: "+QDir::toNativeSeparators(path));continue;
            }
            if(source==Source::Plugins && portableData(f.fileName()))continue;
            const auto ext=f.suffix().toLower();
            if(source==Source::Samples && pluginBundle(ext))continue;
            if(source==Source::Plugins && (ext=="vst3"||ext=="ayplug")){
                if(!linked(f))collect(QFileInfo(real),source,ext);
            }else dirs.append({real,0});
        }
        // Explicit stack so we never descend into a plug-in bundle, junction
        // or linked child. Overlapping roots are visited once per purpose.
        while(!dirs.isEmpty() && !result.truncated){
            if(stop->load())return {};
            const auto d=dirs.takeLast();
            const auto id=Folders::identity(d.path);
            if(seen.contains(id))continue;
            seen.insert(id);
            if(d.depth>depthLimit){
                if(result.warnings.size()<50)result.warnings.push_back("Folder depth limit: "+d.path);
                continue;
            }
            QDirIterator it(d.path,QDir::Files|QDir::Dirs|QDir::NoSymLinks|QDir::NoDotAndDotDot);
            while(it.hasNext()){
                if(stop->load())return {};
                if(++visited>fileLimit || result.entries.size()>=resultLimit){result.truncated=true;break;}
                const auto f=it.nextFileInfo();
                if(linked(f))continue;
                const auto ext=f.suffix().toLower();
                if(f.isDir() && source==Source::Plugins && portableData(f.fileName()))continue;
                if(f.isDir() && !pluginBundle(ext)){
                    dirs.append({f.absoluteFilePath(),d.depth+1});continue;
                }
                collect(f,source,ext);
            }
        }
        if(result.truncated)break;
    }
    std::sort(result.entries.begin(),result.entries.end(),[](const auto& a,const auto& b){
        const int compare=a.name.compare(b.name,Qt::CaseInsensitive);
        return compare?compare<0:a.key<b.key;
    });
    if(result.truncated)result.warnings.push_back("Scan limit reached. Choose more specific folders.");
    return result;
}
} // namespace ui
