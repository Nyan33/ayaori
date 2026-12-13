// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "export.hpp"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QThread>
#include <QTemporaryDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <cmath>
#include <numbers>
#include <iostream>

namespace ui {
int vstSmoke(const QString& dir,const QString& module,const QString& effect) try {
    QDir parent(dir);
    if(!parent.exists() && !QDir().mkpath(dir))throw std::runtime_error("Need a writable smoke directory");
    QTemporaryDir run(parent.filePath("trial-XXXXXX"));
    if(!run.isValid())throw std::runtime_error("Could not isolate this smoke run");
    run.setAutoRemove(false);
    QDir out(run.path());
    Window w(true,out.filePath("smoke.ini"),dir);
    Song score;score.tracks[0].mute=score.tracks[1].mute=true;
    score.tracks[2].clips[0].notes.push_back({score.nextId++,0,2*PPQ,60,104});
    score.tracks[2].clips[0].notes.push_back({score.nextId++,0,2*PPQ,67,104});
    score.tracks[2].clips[1].notes.push_back({score.nextId++,0,PPQ,67,89});
    w.load(score);
    auto wait=[&]{
        QElapsedTimer clock;clock.start();
        while(!w.vstSnapshot()[2] && clock.elapsed()<22000){
            QApplication::processEvents();QThread::msleep(8);
        }
        if(!w.vstSnapshot()[2])throw std::runtime_error("No independently rendered track reached Studio");
    };
    w.attachVst(2,module); wait();
    if(!w.song.tracks[2].external.binding || w.song.tracks[2].clips!=score.tracks[2].clips)
        throw std::runtime_error("VST3 attach changed MIDI or missed binding");
    const auto project=out.filePath("album.ayaori");
    if(!w.saveAs(project))throw std::runtime_error("Could not save VST3 project");
    const auto collect=[&]{
        w.sound.stop(); if(!w.sound.start())throw std::runtime_error("Studio Play did not start");
        std::vector<float> playback(2*48000);
        for(int p=0;p<48000;p+=256)w.sound.pull(playback.data()+p*2,std::min(256,48000-p));
        w.sound.stop();
        return playback;
    };
    const auto poly=collect();
    liveSmoke(w,run.path());
    if(collect()!=poly)throw std::runtime_error("Live input changed the cached arrangement");
    w.keyAction->trigger();
    if(!w.roll->armed())throw std::runtime_error("Could not arm monitor for patch change");
    const auto old=w.song.tracks[2].external;
    QTimer driver;bool changed=false;
    QObject::connect(&driver,&QTimer::timeout,&w,[&]{
        for(auto* dialog:w.findChildren<QDialog*>()){
            if(!dialog->isVisible() || dialog->windowTitle()!="VST3 parameters")continue;
            auto* search=dialog->findChild<QLineEdit*>();auto* list=dialog->findChild<QListWidget*>();
            auto* value=dialog->findChild<QDoubleSpinBox*>();auto* box=dialog->findChild<QDialogButtonBox*>();
            if(!search || !list || !value || !box){dialog->reject();return;}
            search->setText("Mono Mode");
            auto items=list->findItems("Mono Mode",Qt::MatchExactly);
            if(items.size()!=1){dialog->reject();return;}
            list->setCurrentItem(items.front());value->setValue(100);
            changed=true;driver.stop();box->button(QDialogButtonBox::Ok)->click();return;
        }
    });
    driver.start(25);w.editVst();
    QElapsedTimer settle;settle.start();
    while((!changed || w.song.tracks[2].external==old) && settle.elapsed()<22000) {
        QApplication::processEvents();QThread::msleep(8);
    }
    if(!changed || w.song.tracks[2].external==old)throw std::runtime_error("Mono control was not applied");
    wait();
    if(!w.roll->armed() || w.roll->keys.binding!=w.song.tracks[2].external.binding)
        throw std::runtime_error("Live processor kept stale state after parameter change");
    std::vector<float> liveMono;
    if(!w.sound.liveKeys.note(60,104) || !w.sound.liveKeys.note(67,104))
        throw std::runtime_error("No live notes accepted after parameter change");
    settle.restart();
    while(liveMono.size()<2*32000 && settle.elapsed()<8000){
        QApplication::processEvents();
        std::array<float,512> frame{};
        w.sound.pull(frame.data(),256);
        if(std::any_of(frame.begin(),frame.end(),[](float v){return std::abs(v)>.00001f;}))
            liveMono.insert(liveMono.end(),frame.begin(),frame.end());
        QThread::msleep(3);
    }
    if(liveMono.size()<2*32000)throw std::runtime_error("Live patch change was silent");
    w.stop();
    auto played=collect();
    auto energy=[](const auto& audio,double hz){
        double sine=0,cosine=0;
        for(int i=8000;i<32000;++i){
            const double angle=2*std::numbers::pi*hz*i/48000.;
            const double window=.5-.5*std::cos(2*std::numbers::pi*(i-8000)/23999.);
            const double x=window*audio[2*i];
            sine+=x*std::sin(angle);cosine+=x*std::cos(angle);
        }
        return std::hypot(sine,cosine);
    };
    if(energy(poly,391.995)<1. || energy(played,391.995)>.02*energy(poly,391.995) ||
       energy(played,261.626)<.5*energy(poly,261.626))
        throw std::runtime_error("Mono changed the UI but not the expected audio pitches");
    if(energy(liveMono,391.995)>.02*energy(poly,391.995) || energy(liveMono,261.626)<.5*energy(poly,261.626))
        throw std::runtime_error("Live patch did not adopt updated Mono state");
    std::cout<<"Live parameter change reloaded Dexed Mono, old patch and held notes discarded\n";
    if(!w.saveAs(project))throw std::runtime_error("Updated VST3 state could not be saved");
    if(std::none_of(played.begin(),played.end(),[](float s){return std::abs(s)>0.01f;}))
        throw std::runtime_error("Studio playback was silent");
    w.load(Song{}); w.openFile(project); wait();
    auto reopened=collect();
    double signal=0,error=0,drift=0;
    for(size_t i=0;i<played.size();++i){
        const double difference=played[i]-reopened[i];
        drift=std::max(drift,std::abs(difference));signal+=double(played[i])*played[i];error+=difference*difference;
    }
    if(signal<=0 || error/signal>1e-6)throw std::runtime_error("State/output drift after reopening");
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=2*PPQ;
    auto wav=pathOf(out.filePath("reopened.wav"));
    exportSong(w.song,wav,spec,nullptr,w.vstSnapshot());
    auto audio=readWav(wav);
    if(!audio || audio->pcm.size()!=reopened.size())throw std::runtime_error("Wrong export frame count");
    for(size_t i=0;i<reopened.size();++i)if(std::abs(audio->pcm[i]-quantize(reopened[i]))>1)
        throw std::runtime_error("Playback/export mismatch");
    if(!effect.isEmpty()){
        w.attachVstFx(2,effect);
        auto waitFx=[&]{
            QElapsedTimer clock;clock.start();
            while(!w.vstWetSnapshot()[2] && clock.elapsed()<24000){
                QApplication::processEvents();QThread::msleep(8);
            }
            if(!w.vstWetSnapshot()[2])throw std::runtime_error("No independent effect output reached Studio");
        };
        waitFx();
        const auto wet=collect();
        if(wet==reopened)throw std::runtime_error("External insert passed only dry audio");
        w.edit([&]{w.song.tracks[2].externalFx.mix=50;});
        const auto half=collect();
        for(size_t i=0;i<wet.size();++i)
            if(std::abs(half[i]-(wet[i]+reopened[i])*.5f)>1.e-6f)
                throw std::runtime_error("External effect Mix is not a dry/wet blend");
        w.edit([&]{w.song.tracks[2].externalFx.bypass=true;});
        if(collect()!=reopened)throw std::runtime_error("External bypass changed dry samples");
        w.edit([&]{w.song.tracks[2].externalFx.bypass=false;});
        if(!w.saveAs(project))throw std::runtime_error("VST3 effect could not be saved");
        w.load(Song{});w.openFile(project);wait();waitFx();
        const auto recalled=collect();
        double error=0,signal=0;
        for(size_t i=0;i<half.size();++i){
            const auto delta=half[i]-recalled[i];
            error+=double(delta)*delta;signal+=double(half[i])*half[i];
        }
        if(signal<=0 || error/signal>1.e-6 || w.song.tracks[2].externalFx.mix!=50)
            throw std::runtime_error("VST3 effect not restored");
        auto effectWav=pathOf(out.filePath("with-insert.wav"));
        exportSong(w.song,effectWav,spec,nullptr,w.vstSnapshot(),w.vstWetSnapshot());
        auto bounced=readWav(effectWav);
        if(!bounced || bounced->pcm.size()!=recalled.size())throw std::runtime_error("Invalid effect export length");
        for(size_t i=0;i<recalled.size();++i)if(std::abs(bounced->pcm[i]-quantize(recalled[i]))>1)
            throw std::runtime_error("External insert playback/export mismatch");
        std::cout << "Studio VST3 effect: Mix 50%, exact bypass, save/reopen, playback/export agreement\n";
    }
    std::cout << "Studio VST3: Attach, Play, edit Mono, save, reopen and WAV; peak drift=" << drift << '\n';
    return 0;
} catch(const std::exception& e){std::cerr << "VST3 smoke: " << e.what() << '\n';return 1;}
}
