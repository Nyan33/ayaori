// SPDX-License-Identifier: GPL-3.0-only
#include "preferences.hpp"
#include <QFileInfo>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <algorithm>
#include <iterator>

namespace ui {
static constexpr int limitBytes=512*1024;
static bool supported(const QJsonObject& o){
    auto version=o.value("version").toInt();
    return version>=1 && version<=3;
}
static QJsonObject preferencesObject(const QString& path) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)||f.size()>limitBytes)return {};
    return QJsonDocument::fromJson(f.read(limitBytes)).object();
}
Preferences readPreferences(const QString& path){
    Preferences defaults,p;
    if(path.isEmpty())return defaults;
    auto o=preferencesObject(path);
    if(!supported(o))return defaults;
    auto buffer=o.value("bufferFrames").toInt();
    if(std::find(std::begin(Preferences::frameChoices),std::end(Preferences::frameChoices),buffer)!=std::end(Preferences::frameChoices))
        p.bufferFrames=buffer;
    auto bounded=[&](QString key,int lo,int hi,int fallback){
        int n=o.value(key).toInt(fallback);
        return n>=lo&&n<=hi?n:fallback;
    };
    p.velocity=bounded("velocity",1,127,defaults.velocity);
    p.snap=bounded("snap",0,int(timeGrids.size())-1,defaults.snap);
    p.noteLabels=NoteLabels(bounded("noteLabels",0,int(NoteLabels::Flats),int(defaults.noteLabels)));
    p.initialBpm=bounded("newBpm",60,200,defaults.initialBpm);
    p.ghosts=o.value("ghosts").toBool(defaults.ghosts);
    p.audition=o.value("audition").toBool(defaults.audition);
    p.hints=o.value("hints").toBool(defaults.hints);
    p.touch=o.value("touch").toBool(defaults.touch);
    p.startupSound=o.value("startupSound").toBool(defaults.startupSound);
    const auto parent=o.value("projectParent").toString();
    if(parent.size()<=4096 && QDir::isAbsolutePath(parent))p.projectParent=parent;
    const auto jingle=o.value("startupWav").toString();
    if(jingle.size()<=4096 && QDir::isAbsolutePath(jingle))p.startupWav=jingle;
    auto id=o.value("outputId").toString().toLatin1();
    if(id.size()<=2048)p.outputId=QByteArray::fromBase64(id,QByteArray::AbortOnBase64DecodingErrors);
    if(o.value("version").toInt()>=3){
        p.theme=Theme(bounded("theme",0,int(Theme::WarmIvory),int(defaults.theme)));
        p.accent=Accent(bounded("accent",0,int(Accent::Rose),int(defaults.accent)));
        p.folders.systemVst3=o.value("systemVst3").toBool(defaults.folders.systemVst3);
    }
    if(o.value("version").toInt()>=2){
        for(const auto& item:o.value("plugins").toArray())p.folders.add(Source::Plugins,item.toString());
        for(const auto& item:o.value("samples").toArray())p.folders.add(Source::Samples,item.toString());
    }
    return p;
}
bool writePreferences(const QString& path,const Preferences& p) {
    if(path.isEmpty())return false;
    if(QFileInfo::exists(path) && !supported(preferencesObject(path)))return false;
    if(!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly))return false;
    QJsonObject o{{"version",3},{"theme",int(p.theme)},{"accent",int(p.accent)},
                  {"systemVst3",p.folders.systemVst3},
                  {"plugins",QJsonArray::fromStringList(p.folders.paths(Source::Plugins))},
                  {"samples",QJsonArray::fromStringList(p.folders.paths(Source::Samples))},
                  {"projectParent",p.projectParent},{"startupSound",p.startupSound},{"startupWav",p.startupWav},
                  {"outputId",QString::fromLatin1(p.outputId.toBase64())},
                  {"bufferFrames",p.bufferFrames},{"velocity",p.velocity},{"snap",p.snap},
                  {"noteLabels",int(p.noteLabels)},{"newBpm",p.initialBpm},{"ghosts",p.ghosts},{"audition",p.audition},{"hints",p.hints},{"touch",p.touch}};
    auto data=QJsonDocument(o).toJson();
    return data.size()<=limitBytes && f.write(data)==data.size()&&f.commit();
}
} // namespace ui
