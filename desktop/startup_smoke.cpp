// SPDX-License-Identifier: GPL-3.0-only
#include "startup.hpp"
#include "samples.hpp"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QStringList>
#include <cstdio>

namespace ui {
int startupSmoke(const QStringList& args){
    const QString dir=args.value(2);
    if(dir.isEmpty() || !QDir().mkpath(dir))return 1;
    StartupSplash splash(true);
    splash.show();
    splash.advance(StartupStage::Preferences,false);
    if(splash.accessibleDescription()!="Reading preferences")return 2;
    splash.advance(StartupStage::Workspace,false);
    if(splash.accessibleDescription()!="Starting Studio")return 3;
    const auto half=splash.grab().toImage();
    if(half.isNull() || !half.save(dir+"/Splash.png"))return 4;
    splash.advance(StartupStage::Project,true);
    if(splash.accessibleDescription()!="Opening project")return 5;
    splash.advance(StartupStage::Project,true);
    const auto done=splash.grab().toImage();
    if(done==half || !done.save(dir+"/Splash-project.png"))return 6;

    // CI validates the actual optional payload using the same decoder, never
    // opening an audio device or relying on Qt's multimedia plug-in backend.
    if(args.value(3)=="ON"){
        QFile wav(QCoreApplication::applicationDirPath()+"/resources/startup/Ayaori-Spark-Soft-Tail.wav");
        if(!wav.open(QIODevice::ReadOnly))return 7;
        const auto bytes=wav.readAll();
        const auto sample=ayaori::decodeWav({reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())});
        if(!sample || sample->rate!=48000 || sample->channels!=2 || sample->frames()!=170400)return 8;
    }
    std::puts("Studio startup artwork, accessibility stages and offline jingle checks passed");
    return 0;
}
}
