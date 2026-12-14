// SPDX-License-Identifier: GPL-3.0-only
#include "discovery_vst3.hpp"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

namespace ui {
namespace {
bool local(const QFileInfo& item) {
    return !item.isSymLink() && !item.isJunction() && item.isReadable();
}
QFileInfo vstBinary(const QFileInfo& f){
    if(!local(f) || f.suffix()!="vst3")return {};
#ifdef Q_OS_WIN
    if(f.isFile())return f; // pre-bundle Windows VST3
    const auto file=f.fileName();
    #if defined(_M_ARM64) || defined(__aarch64__)
    const auto arch="arm64-win";
    #else
    const auto arch="x86_64-win";
    #endif
#else
    const auto file=f.completeBaseName()+".so";
    #ifdef __aarch64__
    const auto arch="aarch64-linux";
    #else
    const auto arch="x86_64-linux";
    #endif
#endif
    const QFileInfo contents(QDir(f.absoluteFilePath()).filePath("Contents"));
    if(!local(contents)||!contents.isDir())return {};
    const QFileInfo platform(QDir(contents.absoluteFilePath()).filePath(arch));
    if(!local(platform)||!platform.isDir())return {};
    return QFileInfo(QDir(platform.absoluteFilePath()).filePath(file));
}
bool modulePresent(const QFileInfo& f){
    if(!local(f)||!f.isFile()||f.size()<64||f.size()>256*1024*1024)return false;
    QFile source(f.absoluteFilePath());
    if(!source.open(QIODevice::ReadOnly))return false;
    const auto header=source.read(5);
#ifdef Q_OS_WIN
    return header.startsWith("MZ");
#else
    return header==QByteArray::fromHex("7f454c4602");
#endif
}
// The SDK writes JSON5 with trailing commas. Accept the double-quoted
// subset with comments and trailing commas; fall back to an unclassified
// candidate for other dialects. Never evaluate script or load a module.
QByteArray normalize(const QByteArray& raw){
    QByteArray result;result.reserve(raw.size());
    bool quoted=false;
    for(qsizetype i=0;i<raw.size();++i){
        char c=raw.at(i);
        if(quoted){
            result+=c;
            if(c=='\\'&&i+1<raw.size())result+=raw.at(++i);
            else if(c=='"')quoted=false;
        }else if(c=='/'&&i+1<raw.size()&&raw.at(i+1)=='/'){
            while(i<raw.size()&&raw.at(i)!='\n')++i;
        }else if(c=='/'&&i+1<raw.size()&&raw.at(i+1)=='*'){
            auto end=raw.indexOf("*/",i+2);
            if(end<0)return {};
            i=end+1;
        }else if(c!=' '&&c!='\t'&&c!='\r'&&c!='\n'){
            if(c=='"')quoted=true;
            if((c==']'||c=='}')&&result.endsWith(','))result.chop(1);
            result+=c;
        }
    }
    return result;
}
QJsonArray metadata(const QFileInfo& bundle,qint64& budget){
    if(!bundle.isDir()||budget<=0)return {};
    const QDir contents(bundle.absoluteFilePath()+"/Contents");
    const QFileInfo resources(contents.filePath("Resources"));
    const auto path=local(resources)&&resources.isDir()&&
        QFileInfo::exists(contents.filePath("Resources/moduleinfo.json"))?
        contents.filePath("Resources/moduleinfo.json"):contents.filePath("moduleinfo.json");
    QFileInfo info(path);
    if(!local(info)||!info.isFile()||info.size()>128*1024||info.size()>budget)return {};
    QFile file(path);if(!file.open(QIODevice::ReadOnly))return {};
    const auto bytes=file.read(128*1024+1);
    budget-=bytes.size();
    if(bytes.size()>128*1024)return {};
    return QJsonDocument::fromJson(normalize(bytes)).object().value("Classes").toArray();
}
QString caption(QString value){
    for(auto& c:value)if(!c.isPrint())c=QChar(' ');
    return value.simplified().left(120);
}
}
QList<Entry> vst3Candidates(Entry base,const QFileInfo& bundle,bool hasWorker,qint64& budget){
    base.category="VST3";
    base.device=Device::Vst3;
    if(!modulePresent(vstBinary(bundle))){
        base.reason="Missing or incompatible VST3 binary for this platform";return {base};
    }
    if(!hasWorker)base.reason="VST3 host unavailable in this Studio build";
    QList<Entry> out;
    QSet<QString> seen;
    const auto classes=metadata(bundle,budget);
    static const QRegularExpression cid("^[0-9A-Fa-f]{32}$");
    for(const auto& item:classes){
        if(out.size()>=64)break;
        const auto obj=item.toObject();
        if(obj.value("Category").toString()!="Audio Module Class")continue;
        const auto kinds=obj.value("Sub Categories").toArray();
        const bool instrument=kinds.contains("Instrument"),fx=kinds.contains("Fx");
        const auto id=obj.value("CID").toString().toLower();
        if((!instrument&&!fx)||!cid.match(id).hasMatch()||seen.contains(id))continue;
        seen.insert(id);
        auto entry=base;
        const auto name=caption(obj.value("Name").toString());
        if(!name.isEmpty())entry.name=name;
        entry.detail=caption(obj.value("Vendor").toString())+" · "+base.name;
        entry.role=instrument?Role::Instrument:Role::Effect;
        entry.vstClass=id;
        entry.key+=":"+id;
        out.append(std::move(entry));
    }
    if(out.isEmpty()){
        base.detail="VST3 · Type checked on load";
        return {base};
    }
    // A single processor can be selected by the worker from the real
    // factory. Only multi-class bundles need a specific processor ID.
    if(out.size()==1)out.front().vstClass.clear();
    return out;
}
} // namespace ui
