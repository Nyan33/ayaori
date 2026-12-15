// SPDX-License-Identifier: GPL-3.0-only
#include "first_run_state.hpp"
#include "folders.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace ui::setup {
namespace {
QString sidecar(const QString& preferences){
    return QFileInfo(preferences).dir().filePath("studio-setup.json");
}
const QStringList pages{"welcome","updates","themes","plugins","done"};
constexpr int version=2;
constexpr qint64 limit=32768;
bool token(QString s){
    if(s.size()>64)return false;
    for(const QChar c:s)if(!(c>='a'&&c<='z') && !(c>='0'&&c<='9') && c!='-')return false;
    return true;
}
}

State State::read(const QString& preferences){
    State state;
    if(preferences.isEmpty()){state.status=Status::Unreadable;return state;}
    QFile file(sidecar(preferences));
    if(!file.exists()){
        if(QFileInfo::exists(preferences))state.status=Status::Existing;
        return state;
    }
    state.status=Status::Unreadable;
    if(!file.open(QIODevice::ReadOnly)||file.size()>limit)return state;
    const auto json=QJsonDocument::fromJson(file.read(limit+1)).object();
    const auto storedVersion=json.value("version").toInt();
    const auto storedPage=json.value("page").toString();
    // The removed first step maps to Welcome; all subsequent page keys
    // are stable. Older voice consent has no effect on a current profile.
    const auto page=pages.indexOf(storedVersion==1 && storedPage=="guide"?"welcome":storedPage);
    const auto status=json.value("status").toString();
    if((storedVersion!=1 && storedVersion!=version) || page<0 ||
       !json.value("checkUpdates").isBool() ||
       !json.value("pluginRoot").isString() || !json.value("theme").isString() ||
       !json.value("selected").isArray())return state;
    const auto root=json.value("pluginRoot").toString();
    const auto theme=json.value("theme").toString();
    if((!root.isEmpty()&&Folders::normalized(root)!=root)||!token(theme))return state;
    const auto ids=json.value("selected").toArray();
    if(ids.size()>64)return state;
    for(const auto& item:ids){
        const auto id=item.toString();
        if(id.isEmpty()||!token(id)||state.selected.contains(id))return state;
        state.selected.append(id);
    }
    if(status=="complete" && Page(page)==Page::Done)state.status=Status::Complete;
    else if(status=="started" && Page(page)!=Page::Done)state.status=Status::Started;
    else if(status=="later" && Page(page)!=Page::Done)state.status=Status::Later;
    else return state;
    state.page=Page(page);
    state.updates=json.value("checkUpdates").toBool();
    state.root=root;state.theme=theme;
    return state;
}
bool State::write(const QString& preferences) const{
    if(preferences.isEmpty() || (status!=Status::Complete && status!=Status::Started && status!=Status::Later) ||
       ((status==Status::Complete)!=(page==Page::Done)) || int(page)<0 || int(page)>=pages.size() ||
       read(preferences).status==Status::Unreadable)return false;
    if(!QDir().mkpath(QFileInfo(preferences).absolutePath()))return false;
    const QString disposition=status==Status::Complete?"complete":status==Status::Started?"started":"later";
    const auto json=QJsonDocument(QJsonObject{
        {"version",version},{"page",pages.at(int(page))},{"status",disposition},
        {"checkUpdates",updates},{"theme",theme},
        {"pluginRoot",root},{"selected",QJsonArray::fromStringList(selected)}
    }).toJson();
    QSaveFile file(sidecar(preferences));
    return json.size()<=limit && file.open(QIODevice::WriteOnly)
        && file.write(json)==json.size() && file.commit();
}

}
