// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QByteArray>
#include <QString>

namespace ui {
struct Preferences {
    QByteArray outputId;
    int bufferFrames=1024;
    int snap=0,velocity=96,initialBpm=120;
    bool audition=true,ghosts=true,hints=true,touch=false;
    bool operator==(const Preferences&) const=default;
};
// Versioned local application state, never stored in .ayaori song files.
Preferences readPreferences(const QString& path);
bool writePreferences(const QString& path,const Preferences& options);
}
