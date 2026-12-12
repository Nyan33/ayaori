// SPDX-License-Identifier: GPL-3.0-only
#include "library.hpp"
#include <QMimeData>
#include <QUrl>
#include "../src/devices/fx.hpp"
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace ui {
QList<Entry> builtins(){
    QList<Entry> out;
    out.append({"kinu","Kinu","Synth","Wavetable · Sample · Filter · LFO",{},Role::Instrument,Device::Kinu,{}});
    out.append({"native","Track source","Instrument","Restore the original track sound",{},Role::Instrument,Device::Native,{}});
    out.append({"factory","Thread Studies","SoundFont","Two factory patches",{},Role::Instrument,Device::Factory,{}});
    auto asText=[](std::string_view s){return QString::fromUtf8(s.data(),qsizetype(s.size()));};
    for(const auto& item:ayaori::devices::FxCatalog){
        if(!item.latencyFrames)out.append({asText(item.key),asText(item.name),asText(item.category),
                                          asText(item.detail),{},Role::Effect,Device::Insert,{}});
    }
    return out;
}
Library::Library(QObject* parent):QAbstractListModel(parent),items(builtins()){}
Library::~Library(){if(running)running->store(true);}
Qt::ItemFlags Library::flags(const QModelIndex& idx) const{
    auto base=QAbstractListModel::flags(idx);
    auto e=entry(idx.row());
    return e&&e->available()&&e->device==Device::Wave?base|Qt::ItemIsDragEnabled:base;
}
QMimeData* Library::mimeData(const QModelIndexList& indexes) const {
    if(indexes.size()!=1||!flags(indexes.front()).testFlag(Qt::ItemIsDragEnabled))return nullptr;
    auto data=new QMimeData;
    data->setUrls({QUrl::fromLocalFile(entry(indexes.front().row())->location)});
    return data;
}
QVariant Library::data(const QModelIndex& idx,int role) const {
    auto item=entry(idx.row());
    if(!idx.isValid() || !item)return {};
    switch(role){
    case Qt::DisplayRole:return item->name;
    case Qt::AccessibleTextRole:return item->name+" • "+item->category+(item->reason.isEmpty()?"":" • "+item->reason);
    case Qt::ToolTipRole:return ((item->reason.isEmpty()?item->detail:item->reason)+(item->location.isEmpty()?"":"\n"+item->location)).toHtmlEscaped();
    case Qt::UserRole:return item->key;
    default:return {};
    }
}
void Library::reset(Scan scan){
    beginResetModel();
    items=builtins();
    items.append(std::move(scan.entries));
    problems=std::move(scan.warnings);
    endResetModel();
}
void Library::scan(const Folders& updated){
    ++request;
    roots=updated;
    // Only one disk traversal per window. A burst of changes replaces a
    // pending request, never starts a matching burst of concurrent traversals.
    if(running)running->store(true);else start();
    reset({});
}
void Library::start(){
    auto* watcher=new QFutureWatcher<Scan>(this);
    running=std::make_shared<std::atomic_bool>(false);
    connect(watcher,&QFutureWatcher<Scan>::finished,this,[this,watcher,ticket=request]{
        watcher->deleteLater();
        if(ticket!=request){start();return;}
        running.reset();
        finished=ticket;
        reset(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([dirs=roots,stop=running]{
        try{return discover(dirs,stop);}
        catch(...){Scan error;error.warnings.append("Could not read the selected folders");return error;}
    }));
}
} // namespace ui
