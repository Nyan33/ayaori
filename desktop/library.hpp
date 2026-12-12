// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "folders.hpp"
#include <QAbstractListModel>
#include <QStringList>
#include <atomic>
#include <memory>

namespace ui {
enum class Role { Instrument, Effect, Sample, Unknown };
enum class Device { Native, Factory, Kinu, Insert, Wave, Font, External };
struct Entry {
    QString key,name,category,detail,location;
    Role role=Role::Unknown;
    Device device=Device::External;
    QString reason;
    bool available() const { return device!=Device::External && reason.isEmpty(); }
};
struct Scan {
    QList<Entry> entries;
    QStringList warnings;
    bool truncated=false;
};
using StopFlag=std::shared_ptr<std::atomic_bool>;
Scan discover(const Folders&,const StopFlag&);
QList<Entry> builtins();

class Library final : public QAbstractListModel {
    Folders roots;
    StopFlag running;
    quint64 request=0,finished=0;
    QList<Entry> items;
    QStringList problems;
    void start();
    void reset(Scan);
public:
    explicit Library(QObject* parent=nullptr);
    ~Library() override;
    void scan(const Folders&);
    bool scanning() const {return bool(running);}
    const QStringList& warnings() const {return problems;}
    quint64 revision() const {return finished;}
    int rowCount(const QModelIndex& parent={}) const override {return parent.isValid()?0:int(items.size());}
    Qt::ItemFlags flags(const QModelIndex& idx) const override;
    QStringList mimeTypes() const override{return {"text/uri-list"};}
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    QVariant data(const QModelIndex&,int role) const override;
    const Entry* entry(int row) const {return row>=0 && row<items.size()?&items[row]:nullptr;}
};
} // namespace ui
