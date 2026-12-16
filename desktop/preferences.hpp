// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "folders.hpp"
#include <QByteArray>
#include <QString>

namespace ui {
// IDs 0–2 are the original v3 preferences values. Keep Olive available
// for installs that already selected it, but not as a seventh new finish.
enum class Theme { Graphite, Midnight, Olive, Blackout, SakuraMilk, SilverDesk, WarmIvory };
enum class Accent { Automatic, Amber, Sky, Mint, Lilac, Rose };
// This is an editor notation choice, never a project transposition.
enum class NoteLabels { Automatic, Sharps, Flats };
struct Preferences {
    NoteLabels noteLabels=NoteLabels::Automatic;
    Theme theme=Theme::Graphite;
    Accent accent=Accent::Automatic;
    Folders folders;
    static constexpr int frameChoices[]={128,256,512,1024,2048,4096};
    QByteArray outputId;
    int bufferFrames=1024;
    int snap=0,velocity=96,initialBpm=120;
    QString projectParent; // Last successful parent, never a project-controlled path.
    QString startupWav; // Empty selects the package default; never part of a song.
    bool startupSound=true;
    bool audition=true,ghosts=true,hints=true,touch=false;
    bool operator==(const Preferences&) const=default;
};
// Versioned local application state, never stored in .ayaori song files.
Preferences readPreferences(const QString& path);
bool writePreferences(const QString& path,const Preferences& options);
}
