// SPDX-License-Identifier: GPL-3.0-only
#include "library.hpp"
#include <QMimeData>
#include <QUrl>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace ui {
Library::Library(QObject* parent,ScanConfig options):QAbstractListModel(parent),config(options){}
Library::~Library(){if(running)running->store(true);}
Qt::ItemFlags Library::flags(const QModelIndex& idx) const{
    auto base=QAbstractListModel::flags(idx);
    auto e=entry(idx.row());
    base&=~Qt::ItemIsDragEnabled;
    if(e && e->available() && (e->device==Device::Wave || e->device==Device::Font ||
       (pluginEntry(*e) && e->role==Role::Instrument)))base|=Qt::ItemIsDragEnabled;
    return base;
}
QMimeData* Library::mimeData(const QModelIndexList& indexes) const {
    if(indexes.size()!=1||!flags(indexes.front()).testFlag(Qt::ItemIsDragEnabled))return nullptr;
    auto data=new QMimeData;
    const auto* item=entry(indexes.front().row());
    data->setData("application/x-ayaori-catalog",item->key.toUtf8());
    if(item->device==Device::Wave)data->setUrls({QUrl::fromLocalFile(item->location)});
    return data;
}
QVariant Library::data(const QModelIndex& idx,int role) const {
    auto item=entry(idx.row());
    if(!idx.isValid() || !item)return {};
    switch(role){
    case Qt::DisplayRole:return item->name;
    case Qt::AccessibleTextRole:{
        const auto role=item->role==Role::Instrument?" • Instrument":item->role==Role::Effect?" • Effect":"";
        return item->name+role+" • "+item->category+(item->reason.isEmpty()?"":" • "+item->reason);
    }
    case Qt::ToolTipRole:return ((item->reason.isEmpty()?item->detail:item->reason)+(item->location.isEmpty()?"":"\n"+item->location)).toHtmlEscaped();
    case Qt::UserRole:return item->key;
    default:return {};
    }
}
void Library::reset(Scan scan){
    beginResetModel();
    items=std::move(scan.entries);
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
    watcher->setFuture(QtConcurrent::run([dirs=roots,stop=running,options=config]{
        try{return discover(dirs,stop,options);}
        catch(...){Scan error;error.warnings.append("Could not read the selected folders");return error;}
    }));
}
} // namespace ui
