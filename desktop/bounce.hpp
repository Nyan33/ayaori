// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "output_codec.hpp"

namespace ui::bounce {
struct Stamp {
    bool exists=false;
    qint64 size=0,modified=0,born=0;
    quint64 device=0,inode=0;
    bool operator==(const Stamp&) const =default;
};
struct Target {
    QString file;
    int bus;
    Format format;
    Stamp prior;
};
struct Batch {
    ayaori::ExportSpec spec;
    Formats formats;
    QString folder; // set only when publishing an entire stem folder
    QList<Target> files;
    QStringList collisions() const;
};
// Never interpret an unknown dotted suffix as an extension. In particular
// "Take.v2.WAV" becomes "Take.v2.flac", and "Take.v2" keeps the .v2.
QString outputPath(QString requested,QString extension);
Batch prepare(const ayaori::Song&,QString absolute,const ayaori::ExportSpec&,const Formats&);
void render(const Batch&,const ayaori::Song&,ayaori::ExportMonitor*,const ayaori::ExternalAudio& external={},
            const ayaori::ExternalAudio& wet={},const ayaori::AyAudio& ay={},
            const ayaori::devices::ExternalEffectFactory& effects={});
}
