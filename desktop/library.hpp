// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "folders.hpp"
#include <QAbstractListModel>
#include <QStringList>
#include <atomic>
#include <memory>

namespace ui {
enum class Role { Instrument, Effect, Sample, Unknown };
enum class Device { Native, Factory, Kinu, Insert, Wave, Font, External, Vst3, MidiOut, Ayplug };
struct Entry {
    QString key,name,category,detail,location;
    Role role=Role::Unknown;
    Device device=Device::External;
    QString reason;
    QString vstClass{};
    QString ayId{},ayPin{};
    bool available() const { return device!=Device::External && reason.isEmpty(); }
};
struct Scan {
    QList<Entry> entries;
    QStringList warnings;
    bool truncated=false;
};
using StopFlag=std::shared_ptr<std::atomic_bool>;
struct ScanConfig {
    bool vstWorker=false;
    bool systemLocations=false;
};
Scan discover(const Folders&,const StopFlag&,ScanConfig={});
// Availability is not a role. A readable, unclassified VST3 must never
// masquerade as an instrument *and* an effect in the two pickers.
inline bool pluginEntry(const Entry& e){
    if(!e.available())return false;
    if(e.device==Device::Ayplug)return e.role==Role::Instrument || (e.role==Role::Effect && e.ayId=="org.ayaori.neptunia");
    return e.device==Device::Vst3 && (e.role==Role::Instrument || e.role==Role::Effect);
}

class Library final : public QAbstractListModel {
    Folders roots;
    ScanConfig config;
    StopFlag running;
    quint64 request=0,finished=0;
    QList<Entry> items;
    QStringList problems;
    void start();
    void reset(Scan);
public:
    explicit Library(QObject* parent=nullptr,ScanConfig config={});
    ~Library() override;
    void scan(const Folders&);
    bool scanning() const {return bool(running);}
    const QStringList& warnings() const {return problems;}
    quint64 revision() const {return finished;}
    int rowCount(const QModelIndex& parent={}) const override {return parent.isValid()?0:int(items.size());}
    Qt::ItemFlags flags(const QModelIndex& idx) const override;
    QStringList mimeTypes() const override{return {"text/uri-list","application/x-ayaori-catalog"};}
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    QVariant data(const QModelIndex&,int role) const override;
    const Entry* entry(int row) const {return row>=0 && row<items.size()?&items[row]:nullptr;}
};
} // namespace ui
