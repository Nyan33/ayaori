// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "panel.hpp"
#include "preview.hpp"
#include "project.hpp"
#include "wav.hpp"
#include <QApplication>
#include <QAudioDevice>
#include <QAudioSink>
#include <QFileDialog>
#include <QMainWindow>
#include <QInputDialog>
#include <QMenuBar>
#include <QMediaDevices>
#include <QMessageBox>
#include "../../portable/dialog.hpp"
#include <QStatusBar>
#include <QTimer>
#include <iostream>

namespace ay::ui {
static fs::path filePath(const QString& path) {
#ifdef _WIN32
    return path.toStdWString();
#else
    return path.toStdString();
#endif
}
class Studio final:public QMainWindow {
    const Module& module;
    AyPanel* panel;
    ayaori::portable::Location patchHome;
    QAudioFormat format;
    std::unique_ptr<Preview> source;
    std::unique_ptr<QAudioSink> sink;
    void stop() {
        if(sink) sink->stop();
        sink.reset();source.reset();
    }
    template<class F> void guarded(F f) {
        try{f();}catch(const std::exception& e){QMessageBox::warning(this,"Instrument",e.what());}
    }
    void listen(std::unique_ptr<Preview> next) {
        stop();
        auto audio=QMediaDevices::defaultAudioOutput();
        if(audio.isNull() || !audio.isFormatSupported(format)) {
            statusBar()->showMessage("48 kHz stereo output unavailable. File → Render WAV still works.");return;
        }
        source=std::move(next);
        sink=std::make_unique<QAudioSink>(audio,format);
        sink->setBufferSize(4096);
        sink->start(source.get());
        statusBar()->showMessage(sink->error()==QAudio::NoError?audio.description():"Audio start failed",2500);
    }
    void save() {
        auto data=panel->state();
        const auto path=ayaori::portable::saveDialog(this,patchHome,"Save instrument","aypreset",data);
        if(!path.isEmpty())statusBar()->showMessage("Saved: "+path,8000);
    }
    void open() {
        auto path=QFileDialog::getOpenFileName(this,"Open instrument",ayaori::portable::initialFolder(patchHome),
                                              "Ayaori preset (*.aypreset)");
        if(path.isEmpty())return;
        check(panel->restore(readBounded(filePath(path),AY_MAX_STATE)),"invalid or incompatible preset");
        stop();
        statusBar()->showMessage("Loaded: "+QDir::toNativeSeparators(path),8000);
    }
    void song(bool exportFile) {
        auto input=QFileDialog::getOpenFileName(this,"Open prototype session",{},"Ayaori (*.ayaori)");
        if(input.isEmpty())return;
        auto song=ayaori::readSong(filePath(input));
        bool ok=false;
        int track=QInputDialog::getInt(this,"Assign instrument","Replace track in this preview",3,1,3,1,&ok);
        if(!ok)return;
        auto feed=std::make_unique<Preview>(module,panel->state(),panel->lane(),song,track-1);
        if(exportFile)write(*feed);else listen(std::move(feed));
    }
    void midi(bool exportFile) {
        auto path=QFileDialog::getOpenFileName(this,"MIDI channels 1 through "+
            QString::number(module.api->lane_count)+" map directly to this chip",{},"MIDI (*.mid *.midi)");
        if(path.isEmpty())return;
        auto song=readMidi(readBounded(filePath(path),maxMidiBytes),*module.api);
        auto report=QString("%1 notes · %2 stolen · %3 unsupported events skipped")
            .arg(song.strikes).arg(song.steals).arg(song.ignored);
        auto feed=std::make_unique<Preview>(module,panel->state(),std::move(song));
        if(exportFile){if(write(*feed))statusBar()->showMessage(report,6000);}
        else {listen(std::move(feed));if(sink)statusBar()->showMessage(report,6000);}
    }
    uint32_t key() const {return module.api->lane_count==5 && panel->lane()==4?36:60;}
    bool write(Preview& audio) {
        auto path=QFileDialog::getSaveFileName(this,"Render to a new file",{},"WAV (*.wav)");
        if(path.isEmpty())return false;
        auto n=audio.bytesAvailable();
        auto data=audio.read(n);
        check(data.size()==n && !(n%4),"short render");
        std::vector<float> samples(size_t(n/2));
        for(size_t j=0;j<samples.size();j++) {
            int16_t v;std::memcpy(&v,data.data()+2*j,2);samples[j]=v/32767.f;
        }
        ay::wav(filePath(path),samples,48000);
        statusBar()->showMessage("WAV saved",1800);return true;
    }
public:
    explicit Studio(const Module& mod):module(mod),
        patchHome(ayaori::portable::Location::external(mod.path,mod.api->id)) {
        panel=new AyPanel(mod,this);setCentralWidget(panel);setWindowTitle(mod.api->name);
        format.setSampleRate(48000);format.setChannelCount(2);format.setSampleFormat(QAudioFormat::Int16);
        auto* menu=menuBar()->addMenu("&File");
        menu->addAction("Open preset…",QKeySequence::Open,this,[this]{guarded([&]{open();});});
        menu->addAction("Save preset…",QKeySequence::Save,this,[this]{guarded([&]{save();});});
        menu->addSeparator();
        menu->addAction("Render riff to WAV…",this,[this]{guarded([&]{
            Preview next(module,panel->state(),panel->lane(),key(),true);write(next);
        });});
        menu->addAction("Preview multichannel MIDI…",this,[this]{guarded([&]{midi(false);});});
        menu->addAction("Render MIDI to WAV…",this,[this]{guarded([&]{midi(true);});});
        menu->addSeparator();
        menu->addAction("Preview .ayaori song…",this,[this]{guarded([&]{song(false);});});
        menu->addAction("Render .ayaori to WAV…",this,[this]{guarded([&]{song(true);});});
        auto* play=menuBar()->addMenu("&Play");
        play->addAction("Audition riff",QKeySequence(Qt::Key_Space),this,[this]{panel->audition(key(),true);});
        play->addAction("Stop",QKeySequence(Qt::Key_Escape),this,[this]{stop();});
        panel->audition=[this](uint32_t key,bool riff){guarded([&]{
            listen(std::make_unique<Preview>(module,panel->state(),panel->lane(),key,riff));
        });};
        panel->stop=[this]{stop();};
        setStyleSheet("QMenuBar, QMenu, QStatusBar {background:#17191d; color:#e7e9ed;} "
                      "QMenuBar::item:selected, QMenu::item:selected {background:#414652;}");
        resize(780,770);
    }
    ~Studio() override {stop();}
};
}
