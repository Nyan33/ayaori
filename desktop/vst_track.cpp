// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "export.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFile>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QMessageBox>
#include <QProcess>
#include <QTemporaryDir>
#include <QtConcurrentRun>
#include <cmath>

namespace ui {
QString vstWorkerPath() {
    return QDir(QCoreApplication::applicationDirPath()).filePath(
#ifdef Q_OS_WIN
        "ayaori-vst3-worker.exe"
#else
        "ayaori-vst3-worker"
#endif
    );
}
namespace {
bool sameInput(const Song& a,const Song& b,int t) {
    const auto& x=a.tracks[t];const auto& y=b.tracks[t];
    if(x.external!=y.external || x.clips!=y.clips || x.placements!=y.placements || a.bpm!=b.bpm)return false;
    return a.find({Param::Tempo,0})==nullptr && b.find({Param::Tempo,0})==nullptr
        ? true : a.automation==b.automation;
}
bool sameFxInput(const Song& a,const Song& b,int t) {
    return sameInput(a,b,t) && a.tracks[t].externalFx.source==b.tracks[t].externalFx.source &&
        a.tracks[t].gain==b.tracks[t].gain && a.tracks[t].mute==b.tracks[t].mute &&
        a.tracks[t].balance==b.tracks[t].balance && a.tracks[t].sample==b.tracks[t].sample &&
        a.rack.instruments[t]==b.rack.instruments[t] && a.automation==b.automation;
}
struct Reply { QString error; SamplePtr audio; std::shared_ptr<const VstBinding> binding; QByteArray controls{}; };
enum class Job { Bind, Relink, Render, Controls, Param, BindFx, RelinkFx, Fx };
Reply invoke(const Song& song,int t,const QString& path,const QString& worker,Job mode,quint32 param=0,double value=0,SamplePtr instrument={}) try {
    QTemporaryDir tmp;
    if(!tmp.isValid())return {"Could not allocate private VST3 workspace.",{},{}};
    const auto input=tmp.filePath("session.ayaori");
    const auto output=tmp.filePath((mode==Job::Render || mode==Job::Fx)?"stem.wav":mode==Job::Controls?"params.tsv":"linked.ayaori");
    saveSong(song,pathOf(input));
    const auto dryPath=tmp.filePath("dry.wav");
    if(mode==Job::Fx){
        Song dry=song;
        dry.master=100;
        dry.rack.bus={};
        for(auto& channel:dry.tracks)channel.externalFx={};
        ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.source=Bus(t);
        ExternalAudio renders{};renders[t]=std::move(instrument);
        exportSong(dry,pathOf(dryPath),spec,nullptr,renders);
    }
    QProcess process;
    process.setWorkingDirectory(tmp.path());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    QStringList args{mode==Job::Bind?"bind":mode==Job::Controls?"controls":mode==Job::Param?"param":"render",
                     input,QString::number(t+1),path};
    if(mode==Job::BindFx)args[0]="bind-fx";
    if(mode==Job::Relink)args[0]="relink";
    if(mode==Job::RelinkFx)args[0]="relink-fx";
    if(mode==Job::Fx){args[0]="effect";args<<dryPath;}
    if(mode==Job::Bind || mode==Job::BindFx)args<<"auto";
    if(mode==Job::Param)args<<QString::number(param)<<QString::number(value,'g',14)<<"--confirmed";
    args<<output;
    process.start(worker,args);
    if(!process.waitForStarted(4000))return {"Could not start the VST3 worker.",{},{}};
    if(!process.waitForFinished(18000)){
        process.kill(); process.waitForFinished(2000);
        return {"VST3 worker stopped responding.",{},{}};
    }
    if(process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0)
        return {"The VST3 worker rejected this plug-in or the saved state.",{},{}};
    if(mode==Job::Bind || mode==Job::Param || mode==Job::Relink)return {{},{},readSong(pathOf(output)).tracks[t].external.binding};
    if(mode==Job::BindFx || mode==Job::RelinkFx)return {{},{},readSong(pathOf(output)).tracks[t].externalFx.source.binding};
    if(mode==Job::Controls){
        QFile data(output);
        if(!data.open(QIODevice::ReadOnly) || data.size()>4*1024*1024)return {"Invalid parameter list.",{},{}};
        return {{},{},{},data.readAll()};
    }
    return {{},readWav(pathOf(output)),{}};
} catch(const std::exception& e){return {QString::fromUtf8(e.what()),{},{}};}
}
ExternalAudio Window::vstSnapshot() const {
    ExternalAudio out{};
    for(int t=0;t<3;++t) {
        const auto& slot=vstSlots[t];
        if(slot.source && slot.audio && sameInput(*slot.source,song,t))out[t]=slot.audio;
    }
    return out;
}
Plan Window::compileLive(const Song& source) const {
    auto plan=compile(source);
    for(int t=0;t<3;++t){
        const auto& synth=vstSlots[t];
        const auto& fx=vstFxSlots[t];
        if(synth.source && synth.audio && sameInput(*synth.source,source,t))plan.vstAudio[t]=synth.audio;
        if(fx.source && fx.audio && source.tracks[t].externalFx.enabled() && sameFxInput(*fx.source,source,t))
            plan.vstWet[t]=fx.audio;
    }
    return plan;
}
void Window::chooseVst(int target) {
    const auto worker=vstWorkerPath();
    if(!QFileInfo(worker).isExecutable()){error("This build does not include the VST3 worker.");return;}
    // A VST3 bundle is a directory on Linux and generally on Windows.
    const auto path=QFileDialog::getExistingDirectory(this,"Select a .vst3 bundle");
    if(path.isEmpty())return;
    if(!path.endsWith(".vst3",Qt::CaseInsensitive)){error("Choose the .vst3 bundle itself.");return;}
    if(QMessageBox::question(this,"Load VST3 instrument?",
        "Only select a plug-in you trust. Its native code runs in a separate process, not in a security sandbox.",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    attachVst(target<0?track:target,path);
}
void Window::attachVst(int t,const QString& path) {
    if(t<0 || t>=3)return;
    const auto worker=vstWorkerPath();
    if(!QFileInfo(worker).isExecutable()){error("This build does not include the VST3 worker.");return;}
    auto snapshot=song;
    for(const auto& clip:song.tracks[t].clips) {
        if(std::any_of(clip.notes.begin(),clip.notes.end(),[](const Note& n){return n.fine || n.pan || !n.slides.empty();})){
            error("This VST3 prototype supports plain MIDI notes only. Remove slide notes and per-note pan or tuning first.");
            return;
        }
    }
    const auto mode=song.tracks[t].external.binding?Job::Relink:Job::Bind;
    auto* job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,t,path]{
        auto reply=job->result();job->deleteLater();
        if(snapshot!=song)return; // A project/undo transition won.
        if(!reply.binding){error(reply.error.isEmpty()?"No VST3 instrument was loaded.":reply.error);return;}
        auto& current=vstSlots[t];current.selectedBundle=path;current.source.reset();current.audio.reset();
        const auto before=song; song.tracks[t].external.binding=std::move(reply.binding);
        if(before==song)publish();else commit(before);
    });
    job->setFuture(QtConcurrent::run([snapshot,t,path,worker,mode]{return invoke(snapshot,t,path,worker,mode);}));
}
void Window::setVstParameter(int t,quint32 id,double value) {
    if(t<0 || t>=3 || !song.tracks[t].external.binding || vstSlots[t].selectedBundle.isEmpty())return;
    const auto snapshot=song;
    const auto bundle=vstSlots[t].selectedBundle,worker=vstWorkerPath();
    auto* job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,bundle,t]{
        auto reply=job->result();job->deleteLater();
        if(snapshot!=song || vstSlots[t].selectedBundle!=bundle)return;
        if(!reply.binding){error(reply.error);return;}
        edit([&]{song.tracks[t].external.binding=std::move(reply.binding);});
    });
    job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker,id,value]{return invoke(snapshot,t,bundle,worker,Job::Param,id,value);}));
}
void Window::editVst(int target) {
    const int t=target<0?track:target;
    if(!song.tracks[t].external.binding || vstSlots[t].selectedBundle.isEmpty()){
        error("Attach or relink a VST3 instrument on this track first.");return;
    }
    const auto snapshot=song;
    const auto bundle=vstSlots[t].selectedBundle,worker=vstWorkerPath();
    auto* job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,bundle,t]{
        auto reply=job->result();job->deleteLater();
        if(snapshot!=song || vstSlots[t].selectedBundle!=bundle)return;
        if(!reply.error.isEmpty()){error(reply.error);return;}
        QDialog dialog(this);dialog.setWindowTitle("VST3 parameters");
        QVBoxLayout layout(&dialog);
        QLineEdit search(&dialog);search.setPlaceholderText("Find parameter");
        QListWidget list(&dialog);
        QDoubleSpinBox value(&dialog);value.setSuffix(" %");value.setRange(0,100);value.setDecimals(3);value.setEnabled(false);
        QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
        layout.addWidget(&search);layout.addWidget(&list);layout.addWidget(&value);layout.addWidget(&buttons);
        for(const auto& line:reply.controls.split('\n')){
            const auto parts=line.split('\t');if(parts.size()!=4)continue;
            bool ok=false,valid=false,stepsOk=false;const auto id=parts[0].toUInt(&ok);
            const auto steps=parts[1].toInt(&stepsOk);
            const auto amount=parts[2].toDouble(&valid);
            if(!ok || !valid || !stepsOk || !std::isfinite(amount) || amount<0 || amount>1 || steps<0)continue;
            auto* item=new QListWidgetItem(QString::fromUtf8(parts[3]),&list);
            item->setData(Qt::UserRole,id);item->setData(Qt::UserRole+1,amount);item->setData(Qt::UserRole+2,steps);
        }
        connect(&search,&QLineEdit::textChanged,&dialog,[&](const QString& pattern){
            for(int i=0;i<list.count();++i)list.item(i)->setHidden(!list.item(i)->text().contains(pattern,Qt::CaseInsensitive));
            if(list.currentItem() && list.currentItem()->isHidden())list.setCurrentItem(nullptr);
        });
        connect(&list,&QListWidget::currentItemChanged,&dialog,[&](QListWidgetItem* item){
            value.setEnabled(bool(item));
            if(item){const auto step=item->data(Qt::UserRole+2).toInt();
                value.setSingleStep(step?100./step:1);
                value.setValue(100*item->data(Qt::UserRole+1).toDouble());}
        });
        connect(&buttons,&QDialogButtonBox::accepted,&dialog,[&]{if(list.currentItem())dialog.accept();});
        connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        dialog.resize(380,435);search.setFocus();
        if(dialog.exec()!=QDialog::Accepted || snapshot!=song || vstSlots[t].selectedBundle!=bundle)return;
        auto* item=list.currentItem(); if(!item || item->isHidden())return;
        const int steps=item->data(Qt::UserRole+2).toInt();
        const double normal=value.value()/100.;
        const double rounded=steps?std::round(normal*steps)/steps:normal;
        if(std::abs(rounded-item->data(Qt::UserRole+1).toDouble())>0.000005)
            setVstParameter(t,item->data(Qt::UserRole).toUInt(),rounded);
    });
    job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker]{return invoke(snapshot,t,bundle,worker,Job::Controls);}));
}
void Window::refreshVst() {
    for(int t=0;t<3;++t){
        auto& slot=vstSlots[t];
        if(!song.tracks[t].external.binding){slot.audio.reset();slot.source.reset();continue;}
        if(slot.selectedBundle.isEmpty()){
            status->setText("VST3 instrument needs a local bundle: Project → Attach / relink VST3 instrument.");
            continue;
        }
        if(slot.rendering || (slot.source && sameInput(*slot.source,song,t)))continue;
        if(compile(song).frames>30*Rate){
            status->setText("VST3 preview currently supports an arrangement up to 30 seconds.");continue;
        }
        slot.rendering=true;
        const auto snapshot=song;
        const auto bundle=slot.selectedBundle, worker=vstWorkerPath();
        auto* job=new QFutureWatcher<Reply>(this);
        connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,bundle,t]{
            auto reply=job->result();job->deleteLater();
            auto& current=vstSlots[t];current.rendering=false;
            if(current.selectedBundle!=bundle || !sameInput(snapshot,song,t)){refreshVst();return;}
            current.source=snapshot;current.audio=std::move(reply.audio);
            rebuildLive(true);
            if(current.audio && roll->armed())keyHint();
            else status->setText(current.audio?"VST3 track ready":reply.error);
            refreshVstFx();
        });
        status->setText("Rendering VST3 track…");
        job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker]{return invoke(snapshot,t,bundle,worker,Job::Render);}));
    }
}
ExternalAudio Window::vstWetSnapshot() const {
    ExternalAudio out{};
    for(int t=0;t<3;++t){
        const auto& slot=vstFxSlots[t];
        if(song.tracks[t].externalFx.enabled() && slot.source && slot.audio && sameFxInput(*slot.source,song,t))
            out[t]=slot.audio;
    }
    return out;
}
void Window::chooseVstFx(int target) {
    if(!QFileInfo(vstWorkerPath()).isExecutable()){error("This build does not include the VST3 worker.");return;}
    const auto path=QFileDialog::getExistingDirectory(this,"Select a .vst3 effect bundle");
    if(path.isEmpty())return;
    if(!path.endsWith(".vst3",Qt::CaseInsensitive)){error("Choose the .vst3 bundle itself.");return;}
    if(QMessageBox::question(this,"Load VST3 effect?",
        "Only select a plug-in you trust. Its native code runs in a separate process, not in a security sandbox.",
        QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
    attachVstFx(target<0?track:target,path);
}
void Window::attachVstFx(int t,const QString& path) {
    if(t<0 || t>=3)return;
    const auto mode=song.tracks[t].externalFx.source.binding?Job::RelinkFx:Job::BindFx;
    const auto snapshot=song;const auto worker=vstWorkerPath();
    auto* job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,t,path]{
        auto reply=job->result();job->deleteLater();
        if(snapshot!=song)return;
        if(!reply.binding){error(reply.error.isEmpty()?"No VST3 effect was loaded.":reply.error);return;}
        auto& slot=vstFxSlots[t];slot.selectedBundle=path;slot.source.reset();slot.audio.reset();
        const auto before=song; song.tracks[t].externalFx.source.binding=std::move(reply.binding);
        if(before==song)publish();else commit(before);
    });
    job->setFuture(QtConcurrent::run([snapshot,t,path,worker,mode]{return invoke(snapshot,t,path,worker,mode);}));
}
void Window::refreshVstFx() {
    const auto instruments=vstSnapshot();
    for(int t=0;t<3;++t){
        auto& slot=vstFxSlots[t];auto& track=song.tracks[t];
        if(!track.externalFx.source.binding){slot.audio.reset();slot.source.reset();continue;}
        if(!track.externalFx.enabled())continue;
        if(slot.selectedBundle.isEmpty()){
            status->setText("VST3 effect needs a local bundle: Project → Attach / relink VST3 effect.");continue;
        }
        if((track.external.binding && !instruments[t]) || slot.rendering ||
           (slot.source && sameFxInput(*slot.source,song,t)))continue;
        if(compile(song).frames>30*Rate){
            status->setText("VST3 preview currently supports an arrangement up to 30 seconds.");continue;
        }
        slot.rendering=true;
        const auto snapshot=song;const auto bundle=slot.selectedBundle,worker=vstWorkerPath();
        auto* job=new QFutureWatcher<Reply>(this);
        connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,bundle,t]{
            auto reply=job->result();job->deleteLater();
            auto& current=vstFxSlots[t];current.rendering=false;
            if(current.selectedBundle!=bundle || !sameFxInput(snapshot,song,t)){refreshVstFx();return;}
            current.source=snapshot;current.audio=std::move(reply.audio);
            rebuildLive(true);status->setText(current.audio?"VST3 effect ready":reply.error);
        });
        status->setText("Rendering external VST3 effect…");
        job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker,audio=instruments[t]]{
            return invoke(snapshot,t,bundle,worker,Job::Fx,0,0,audio);
        }));
    }
}

}
