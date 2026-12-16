// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "studio_switch.hpp"
#include "project_storage.hpp"
#include <QDialog>

namespace ui {
struct Window;
namespace project {
struct Options {
    StudioSwitch *backup,*collect;
    Options(QVBoxLayout* box,const ayaori::ProjectStorage& settings){
        backup=new StudioSwitch("projectBackup","Back up every 30 minutes");
        collect=new StudioSwitch("projectCollect","Copy audio and SoundFonts");
        backup->setChecked(settings.backup);collect->setChecked(settings.collect);
        backup->setToolTip("Save changed versions to Backups without replacing the open project.");
        collect->setToolTip("Copy original WAV and SF2 files into the project. Existing copies stay with it.");
        box->addWidget(backup);box->addWidget(collect);
    }
};
QString destinationError(const QString& parent,const QString& name);
bool chooseFolder(Window&);
}
}
