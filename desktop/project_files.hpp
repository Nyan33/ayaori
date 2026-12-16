// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "ay_media.hpp"
#include "project.hpp"
#include <QHash>
#include <QSet>
#include <map>

namespace ui {
struct Window;
namespace project {
// GUI state is captured once. Background work never borrows a widget,
// module, sequencer, decoder or audio-device object.
using Links=QHash<QString,QString>;
struct Snapshot {
    std::shared_ptr<const ayaori::Song> content;
    QString from,settings;
    Links approved;
    std::map<std::string,ayaori::sdk::BankPtr> banks;
};
struct Published {
    QString file,warning;
    Links links;
};
Snapshot snapshot(const Window&,std::shared_ptr<const ayaori::Song>);
Published write(const Snapshot&,QString destination,bool fresh);
QString backup(const Snapshot&);
bool resolve(ayaori::Song&,const QString& file,const QString& settings,Links&,QSet<QString>& missingBanks);
QString ivoryKey(const std::string& id);
native::Media recallBank(const QString& file,const std::string& pin,bool soundFont,
                         bool folder,const QString& approvedLink);
}
}
