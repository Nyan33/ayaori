// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "ay_host.hpp"
#include "vst_identity.hpp"
#include "vst_editor.hpp"
#include "vst_parameters.hpp"
#include "../plugin_motion.hpp"
#include "export.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListWidget>
#include <QVBoxLayout>
#include <QFileInfo>
#include <QFutureWatcher>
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
    if(a.endTick()!=b.endTick() || x.active!=y.active || x.external!=y.external || x.clips!=y.clips || x.placements!=y.placements || a.bpm!=b.bpm)return false;
    return samePluginControls(a,b,t,DeviceKind::VstInstrument);
}
bool sameFxInput(const Song& a,const Song& b,int t) {
    return sameInput(a,b,t) && a.tracks[t].generator==b.tracks[t].generator &&
        a.tracks[t].externalFx.source==b.tracks[t].externalFx.source &&
        a.tracks[t].gain==b.tracks[t].gain && a.tracks[t].mute==b.tracks[t].mute &&
        a.tracks[t].balance==b.tracks[t].balance && a.tracks[t].sample==b.tracks[t].sample &&
        a.tracks[t].extraAudio==b.tracks[t].extraAudio &&
        (!a.tracks[t].sample.region || a.autoCrossfade==b.autoCrossfade) &&
        a.rack.instruments[t]==b.rack.instruments[t] && samePluginControls(a,b,t,DeviceKind::VstInsert);
}
struct Reply { QString error; SamplePtr audio; std::shared_ptr<const VstBinding> binding; QByteArray controls{}; };
enum class Job { Bind, Relink, Render, Controls, Param, BindFx, RelinkFx, Fx, ControlsFx, ParamFx };
Reply invoke(const Song& song,int t,const QString& path,const QString& worker,Job mode,quint32 param=0,double value=0,SamplePtr instrument={},QString classId={}) try {
    QTemporaryDir tmp;
    if(!tmp.isValid())return {"Could not allocate private VST3 workspace.",{},{}};
    const auto input=tmp.filePath("session.ayaori");
    const bool fields=mode==Job::Controls || mode==Job::ControlsFx;
    const auto output=tmp.filePath((mode==Job::Render || mode==Job::Fx)?"stem.wav":fields?"params.tsv":"linked.ayaori");
    saveWorkerSnapshot(song,pathOf(input));
    const auto dryPath=tmp.filePath("dry.wav");
    if(mode==Job::Fx){
        auto dry=std::make_unique<Song>(song);
        dry->minimumTicks=dry->endTick();
        // This is a private dry print, before insert processing. Excluding
        // those processors must also exclude their curves, not invalidate
        // the original project or accidentally automate the dry stem.
        std::erase_if(dry->automation,[](const auto& clip){
            const auto& key=clip.target.key;
            return bound(clip.target) && (key.device==DeviceKind::Insert ||
                key.device==DeviceKind::VstInsert || key.kind!=OwnerKind::Track);
        });
        dry->master=100;
        dry->rack.bus={};
        for(auto& channel:dry->tracks)channel.externalFx={};
        ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.source=Bus(t);
        ExternalAudio renders{};renders[t]=std::move(instrument);
        exportSong(*dry,pathOf(dryPath),spec,nullptr,renders);
    }
    QProcess process;
    process.setWorkingDirectory(tmp.path());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    QStringList args{mode==Job::Bind?"bind":mode==Job::Controls?"fields":mode==Job::Param?"param":"render",
                     input,QString::number(t+1),path};
    if(mode==Job::BindFx)args[0]="bind-fx";
    if(mode==Job::ControlsFx)args[0]="fields-fx";
    if(mode==Job::ParamFx)args[0]="param-fx";
    if(mode==Job::Relink)args[0]="relink";
    if(mode==Job::RelinkFx)args[0]="relink-fx";
    if(mode==Job::Fx){args[0]="effect";args<<dryPath;}
    if(mode==Job::Bind || mode==Job::BindFx)args<<(classId.isEmpty()?QStringLiteral("auto"):classId);
    if(mode==Job::Param || mode==Job::ParamFx)args<<QString::number(param)<<QString::number(value,'g',14)<<"--confirmed";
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
    if(mode==Job::BindFx || mode==Job::RelinkFx || mode==Job::ParamFx)return {{},{},readSong(pathOf(output)).tracks[t].externalFx.source.binding};
    if(fields){
        QFile data(output);
        if(!data.open(QIODevice::ReadOnly) || data.size()>4*1024*1024)return {"Invalid parameter list.",{},{}};
        return {{},{},{},data.readAll()};
    }
    return {{},readWav(pathOf(output)),{}};
} catch(const std::exception& e){return {QString::fromUtf8(e.what()),{},{}};}
}
ExternalAudio Window::vstSnapshot() const {
    ExternalAudio out{};
    for(int t=0;t<devices::Master;++t) {
        const auto& slot=vstSlots[t];
        if(slot.source && slot.audio && sameInput(*slot.source,song,t))out[t]=slot.audio;
    }
    return out;
}
Plan Window::compileLive(const Song& source) const {
    auto plan=compile(source);
    plan.ayAudio=ay->snapshot(source);
    plan.externalEffects=ay->effects(source);
    for(int t=0;t<devices::Master;++t){
        const auto& synth=vstSlots[t];
        const auto& fx=vstFxSlots[t];
        if(synth.source && synth.audio && sameInput(*synth.source,source,t))plan.vstAudio[t]=synth.audio;
        if(fx.source && fx.audio && source.tracks[t].externalFx.enabled() && sameFxInput(*fx.source,source,t))
            plan.vstWet[t]=fx.audio;
    }
    return plan;
}
void Window::chooseVst(int target) {
    picker(false,target<0?track:target,0,false,true);
}
void Window::attachVst(int t,const QString& path,QString classId,bool replace,QString name) {
    if(t<0 || t>=devices::Master)return;
    const auto worker=vstWorkerPath();
    if(!QFileInfo(worker).isExecutable()){error("This build does not include the VST3 worker.");return;}
    if(timeline(song,Rate).frame(song.endTick())>30*Rate){error("VST3 playback supports arrangements up to 30 seconds.");return;}
    for(const auto& clip:song.tracks[t].clips) {
        if(std::any_of(clip.notes.begin(),clip.notes.end(),[](const Note& n){return n.slideNote || n.fine || n.pan || !n.slides.empty();})){
            error("This VST3 prototype supports plain MIDI notes only. Remove slide notes and per-note pan or tuning first.");
            return;
        }
    }
    const auto snapshot=std::make_shared<const Song>(song);
    const auto request=++libraryTicket[t];
    const auto mode=song.tracks[t].external.binding&&!replace?Job::Relink:Job::Bind;
    auto* job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,t,path,request,mode,name]{
        auto reply=job->result();job->deleteLater();
        if(request!=libraryTicket[t])return;
        if(*snapshot!=song){error("Project changed while loading the plug-in. Choose the instrument again.");return;}
        if(!reply.binding || !reply.audio){error(reply.error.isEmpty()?"No VST3 instrument was loaded.":reply.error);return;}
        const auto& before=*snapshot;
        auto& current=vstSlots[t];
        const auto old=current;
        if(mode==Job::Bind)song.orphanSource(t);
        else if(song.tracks[t].external.binding->binarySha!=reply.binding->binarySha)
            song.orphanOwner(t,DeviceKind::VstInstrument);
        if(song.rack.instruments[t].midiPort)song.rack.instruments[t]={};
        song.tracks[t].ay={};song.tracks[t].external.binding=std::move(reply.binding);
        if(mode==Job::Bind)activateTrack(t,name.isEmpty()?QFileInfo(path).completeBaseName():name);
        current.selectedBundle=path;current.source=std::make_shared<const Song>(song);
        current.audio=std::move(reply.audio);
        trustedVst.insert(approvalKey(*song.tracks[t].external.binding),path);
        if(before==song)publish();
        else if(!commit(before)){current=old;error("Unable to apply this VST3 instrument.");return;}
        sound.stopPreview();
        if(track!=t)select(t,slot);
        mixer->inspect(t);
    });
    job->setFuture(QtConcurrent::run([snapshot,t,path,worker,mode,classId]{
        // Transactional attach: test the actual worker render on a private
        // copy before replacing a live instrument or creating a new track.
        auto staged=std::make_unique<Song>(*snapshot);
        if(!staged->activate(t))return Reply{"No free clip identities.",{},{}};
        if(mode==Job::Bind)staged->orphanSource(t);
        if(staged->rack.instruments[t].midiPort)staged->rack.instruments[t]={};
        staged->tracks[t].ay={};
        auto linked=invoke(*staged,t,path,worker,mode,0,0,{},classId);
        if(!linked.binding)return linked;
        if(mode==Job::Relink && staged->tracks[t].external.binding->binarySha!=linked.binding->binarySha)
            staged->orphanOwner(t,DeviceKind::VstInstrument);
        staged->tracks[t].external.binding=linked.binding;
        auto rendered=invoke(*staged,t,path,worker,Job::Render);
        if(!rendered.audio)return rendered;
        linked.audio=std::move(rendered.audio);
        return linked;
    }));
}
namespace {
const auto& module(Window& w,int track,bool fx){
    return fx?w.vstFxSlots[track].selectedBundle:w.vstSlots[track].selectedBundle;
}
auto& binding(Window& w,int track,bool fx){
    return fx?w.song.tracks[track].externalFx.source.binding:w.song.tracks[track].external.binding;
}
void applyControl(Window& w,int t,bool fx,quint32 id,double value){
    if(t<0 || t>=devices::Master || !binding(w,t,fx) || module(w,t,fx).isEmpty())return;
    const auto snapshot=std::make_shared<const Song>(w.song);
    const auto request=w.libraryTicket[t];
    const auto bundle=module(w,t,fx),worker=vstWorkerPath();
    auto* job=new QFutureWatcher<Reply>(&w);
    QObject::connect(job,&QFutureWatcher<Reply>::finished,&w,[&w,job,snapshot,bundle,t,request,fx]{
        auto reply=job->result();job->deleteLater();
        if(request!=w.libraryTicket[t] || *snapshot!=w.song || module(w,t,fx)!=bundle)return;
        if(!reply.binding){w.error(reply.error);return;}
        w.edit([&]{binding(w,t,fx)=std::move(reply.binding);});
    });
    job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker,id,value,fx]{
        return invoke(*snapshot,t,bundle,worker,fx?Job::ParamFx:Job::Param,id,value);
    }));
}
void editControls(Window& w,int t,bool fx,bool armAutomation){
    if(t<0 || t>=devices::Master || !binding(w,t,fx) || module(w,t,fx).isEmpty()){
        w.error("Attach or relink the VST3 plug-in on this track first.");return;
    }
    const auto snapshot=std::make_shared<const Song>(w.song);
    const auto request=w.libraryTicket[t];
    const auto bundle=module(w,t,fx),worker=vstWorkerPath();
    const auto view=w.mode;
    const auto stillSelected=[&w,t,view]{
        return w.mode==view && (view==View::Mixer?w.mixer->selectedBus():w.track)==t;
    };
    auto* job=new QFutureWatcher<Reply>(&w);
    QObject::connect(job,&QFutureWatcher<Reply>::finished,&w,[&w,job,snapshot,bundle,worker,t,request,fx,armAutomation,stillSelected]{
        auto reply=job->result();job->deleteLater();
        auto stale=[&]{
            return request!=w.libraryTicket[t] || *snapshot!=w.song || module(w,t,fx)!=bundle;
        };
        if(stale() || (armAutomation && !stillSelected()))return;
        if(!reply.error.isEmpty()){w.error(reply.error);return;}
        vst::Parameters dialog(w,*snapshot,t,fx,bundle,worker,reply.controls);
        if(armAutomation)dialog.armAfterShow();
        if(dialog.exec()!=QDialog::Accepted || stale())return;
        const auto& choice=dialog.result;
        if(choice.mode==vst::Choice::Write){
            applyControl(w,t,fx,choice.id,choice.amount);return;
        }
        if(choice.mode==vst::Choice::Cancelled)return;
        auto key=ControlKey::make(t,fx?DeviceKind::VstInsert:DeviceKind::VstInstrument,choice.id);
        auto target=controlTarget(key,choice.descriptor.steps>0);
        if(choice.mode==vst::Choice::Held && w.song.find(target))w.placeAutomation(target);
        else w.captureParameter(key,choice.descriptor);
    });
    job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker,fx]{
        return invoke(*snapshot,t,bundle,worker,fx?Job::ControlsFx:Job::Controls);
    }));
}
}
void Window::setVstParameter(int t,quint32 id,double value){applyControl(*this,t,false,id,value);}
void Window::editVst(int target,bool armAutomation){editControls(*this,target<0?track:target,false,armAutomation);}
void editVstEffect(Window& w,int t,bool armAutomation){editControls(w,t,true,armAutomation);}
void Window::refreshVst() {
    for(int t=0;t<devices::Master;++t){
        auto& slot=vstSlots[t];
        const auto& binding=song.tracks[t].external.binding;
        if(!binding){slot.audio.reset();slot.source.reset();slot.selectedBundle.clear();continue;}
        slot.selectedBundle=trustedVst.value(approvalKey(*binding));
        if(slot.selectedBundle.isEmpty()){
            status->setText("VST3 instrument needs a local bundle: Project → VST3 → Attach / relink instrument.");
            continue;
        }
        if(slot.rendering || (slot.source && sameInput(*slot.source,song,t)))continue;
        if(timeline(song,Rate).frame(song.endTick())>30*Rate){
            status->setText("This song exceeds the 30 s VST3 preview. Built-in tracks still play; linked VST3 audio is unavailable.");continue;
        }
        slot.rendering=true;
        const auto snapshot=std::make_shared<const Song>(song);
        const auto bundle=slot.selectedBundle, worker=vstWorkerPath();
        auto* job=new QFutureWatcher<Reply>(this);
        connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,bundle,t]{
            auto reply=job->result();job->deleteLater();
            auto& current=vstSlots[t];current.rendering=false;
            if(current.selectedBundle!=bundle || !sameInput(*snapshot,song,t)){refreshVst();return;}
            current.source=snapshot;current.audio=std::move(reply.audio);
            rebuildLive(true);
            if(current.audio && roll->armed())keyHint();
            else status->setText(current.audio?"VST3 track ready":reply.error);
            refreshVstFx();
        });
        status->setText("Rendering VST3 track…");
        job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker]{return invoke(*snapshot,t,bundle,worker,Job::Render);}));
    }
}
ExternalAudio Window::vstWetSnapshot() const {
    ExternalAudio out{};
    for(int t=0;t<devices::Master;++t){
        const auto& slot=vstFxSlots[t];
        if(song.tracks[t].externalFx.enabled() && slot.source && slot.audio && sameFxInput(*slot.source,song,t))
            out[t]=slot.audio;
    }
    return out;
}
void Window::chooseVstFx(int target) {
    picker(true,target<0?track:target,0,false,true);
}
void Window::attachVstFx(int t,const QString& path,QString classId,bool replace) {
    if(t<0 || t>=devices::Master || !song.tracks[t].active)return;
    if(song.tracks[t].ay.binding){error("Use Studio effects with AYPLUG instruments. VST3 print inserts are not supported here.");return;}
    if(song.rack.instruments[t].midiPort){error("MIDI Out sends notes only. Insert audio effects on the receiving track.");return;}
    if(timeline(song,Rate).frame(song.endTick())>30*Rate){error("VST3 playback supports arrangements up to 30 seconds.");return;}
    const auto instrument=vstSnapshot()[t];
    if(song.tracks[t].external.binding&&!instrument){
        error("Load the VST3 instrument and wait for its audio before adding an effect.");return;
    }
    const auto mode=song.tracks[t].externalFx.source.binding&&!replace?Job::RelinkFx:Job::BindFx;
    const auto snapshot=std::make_shared<const Song>(song);
    const auto worker=vstWorkerPath();
    if(!QFileInfo(worker).isExecutable()){error("This build does not include the VST3 worker.");return;}
    const auto request=++libraryTicket[t];
    auto* job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,t,path,request,mode]{
        auto reply=job->result();job->deleteLater();
        if(request!=libraryTicket[t])return;
        if(*snapshot!=song){error("Project changed while loading the plug-in. Choose the effect again.");return;}
        if(!reply.binding||!reply.audio){error(reply.error.isEmpty()?"No VST3 effect was loaded.":reply.error);return;}
        auto& slot=vstFxSlots[t];const auto old=slot;
        trustedVst.insert(approvalKey(*reply.binding),path);
        if(mode==Job::BindFx || song.tracks[t].externalFx.source.binding->binarySha!=reply.binding->binarySha)
            song.orphanOwner(t,DeviceKind::VstInsert);
        song.tracks[t].externalFx.source.binding=std::move(reply.binding);
        slot.selectedBundle=path;slot.source=std::make_shared<const Song>(song);slot.audio=std::move(reply.audio);
        if(*snapshot==song)publish();
        else if(!commit(*snapshot)){slot=old;error("Unable to apply this VST3 effect.");}
    });
    job->setFuture(QtConcurrent::run([snapshot,t,path,worker,mode,classId,instrument]{
        auto staged=std::make_unique<Song>(*snapshot);
        if(mode==Job::BindFx)staged->orphanOwner(t,DeviceKind::VstInsert);
        auto linked=invoke(*staged,t,path,worker,mode,0,0,{},classId);
        if(!linked.binding)return linked;
        if(mode==Job::RelinkFx && staged->tracks[t].externalFx.source.binding->binarySha!=linked.binding->binarySha)
            staged->orphanOwner(t,DeviceKind::VstInsert);
        staged->tracks[t].externalFx.source.binding=linked.binding;
        auto wet=invoke(*staged,t,path,worker,Job::Fx,0,0,instrument);
        if(!wet.audio)return wet;
        linked.audio=std::move(wet.audio);
        return linked;
    }));
}
void Window::refreshVstFx() {
    const auto instruments=vstSnapshot();
    for(int t=0;t<devices::Master;++t){
        auto& slot=vstFxSlots[t];auto& track=song.tracks[t];
        if(!track.externalFx.source.binding){slot.audio.reset();slot.source.reset();slot.selectedBundle.clear();continue;}
        slot.selectedBundle=trustedVst.value(approvalKey(*track.externalFx.source.binding));
        if(!track.externalFx.enabled())continue;
        if(slot.selectedBundle.isEmpty()){
            status->setText("VST3 effect needs a local bundle: Project → VST3 → Attach / relink effect.");continue;
        }
        if((track.external.binding && !instruments[t]) || slot.rendering ||
           (slot.source && sameFxInput(*slot.source,song,t)))continue;
        if(timeline(song,Rate).frame(song.endTick())>30*Rate){
            status->setText("This song exceeds the 30 s VST3 preview. Built-in tracks still play; linked VST3 audio is unavailable.");continue;
        }
        slot.rendering=true;
        const auto snapshot=std::make_shared<const Song>(song);const auto bundle=slot.selectedBundle,worker=vstWorkerPath();
        auto* job=new QFutureWatcher<Reply>(this);
        connect(job,&QFutureWatcher<Reply>::finished,this,[this,job,snapshot,bundle,t]{
            auto reply=job->result();job->deleteLater();
            auto& current=vstFxSlots[t];current.rendering=false;
            if(current.selectedBundle!=bundle || !sameFxInput(*snapshot,song,t)){refreshVstFx();return;}
            current.source=snapshot;current.audio=std::move(reply.audio);
            rebuildLive(true);status->setText(current.audio?"VST3 effect ready":reply.error);
        });
        status->setText("Rendering external VST3 effect…");
        job->setFuture(QtConcurrent::run([snapshot,t,bundle,worker,audio=instruments[t]]{
            return invoke(*snapshot,t,bundle,worker,Job::Fx,0,0,audio);
        }));
    }
}

}
