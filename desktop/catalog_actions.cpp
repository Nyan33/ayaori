// SPDX-License-Identifier: GPL-3.0-only
#include "catalog_view.hpp"
#include "window.hpp"
#include "audio_clip_view.hpp"
#include "ay_host.hpp"
#include "channels.hpp"
#include <QMessageBox>
#include <QDir>
#include "src/devices/factory_bank.hpp"
#include <QDialog>
#include <QPushButton>
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

namespace ui {
namespace {
struct SoundSource {
    SamplePtr wave;
    devices::SoundFont::Ptr font;
    QString error;
};
SoundSource decode(const Entry& e){
    try{
        if(e.device==Device::Wave)return {readSourceWav(pathOf(e.location)),{},{}};
        if(e.device==Device::Factory)return {{},devices::SoundFont::parse(devices::factoryBank()),{}};
        if(e.device==Device::Font)return {{},devices::SoundFont::load(pathOf(e.location)),{}};
        if(e.device==Device::Native)return {};
        return {{},{},"Unsupported sound source."};
    }catch(const std::exception& ex){return {{},{},QString::fromUtf8(ex.what())};}
}
}
void Window::picker(bool effects,int target,int anchor,bool replace,bool vstOnly){
    if(target<0 || target>=int(song.rack.bus.size()) || (!effects&&target>=devices::Master))return;
    if(effects&&!channelVisible(song,target)){error("Add an instrument track first.");return;}
    const bool external=target<devices::Master && !replace && !anchor &&
                        (!effects || !song.tracks[target].ay.binding);
    const bool relink=vstOnly && external && bool(effects?song.tracks[target].externalFx.source.binding:
                                                         song.tracks[target].external.binding);
    auto d=new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);d->setObjectName(effects?"fxCatalog":"instrumentCatalog");
    const auto title=relink?"Relink VST3":effects?(replace?"Replace FX":"Add FX"):
                     channelVisible(song,target)?"Replace instrument":"Add Instrument";
    const auto dest=channelVisible(song,target)?channelName(song,target):QString("Track %1").arg(target+1);
    d->setWindowTitle(QString("%1  ·  %2").arg(title,dest));
    auto layout=column(d,7,5);
    auto top=row(bar(layout,32),7,4);
    label(top,title,ink,15,true);top->addStretch();
    auto titleFont=type(14,true);
    label(top,QFontMetrics(titleFont).elidedText(dest,Qt::ElideMiddle,180),target<devices::Master?trackColor[target]:amber,14,true);
    auto panel=new CatalogView(*this,effects?CatalogUse::Effect:CatalogUse::Instrument,target,replace,external);
    layout->addWidget(panel,1);
    if(relink){
        const auto& channel=song.tracks[target];
        const auto& prior=effects?channel.externalFx.source.binding:channel.external.binding;
        panel->showVst3(QString::fromStdString(prior->classId));
    }else if(vstOnly)panel->showVst3();
    panel->choose=[this,d,anchor,replace,relink](Entry entry,int bus){
        // Keep the picker alive while a modal trust prompt is open. The
        // entry is a value; a rescan may replace the model in that interval.
        if(entry.device==Device::Vst3 || entry.device==Device::Ayplug){
            d->hide();install(entry,bus,anchor,replace,relink);d->accept();
        }else{d->accept();install(entry,bus,anchor,replace);}
    };
    d->resize(388,prefs.touch?514:416);d->open();panel->focusSearch();
}
void Window::install(const Entry& entry,int target,int anchor,bool replace,bool relink,int audioTick){
    if(target<0||target>=int(song.rack.bus.size())||!entry.available())return;
    if(target<devices::Master && song.tracks[target].isAudio() &&
       entry.device!=Device::Wave && entry.device!=Device::Insert && entry.role!=Role::Effect){
        status->setText("Audio track: add a new instrument track instead.");return;
    }
    if(entry.device==Device::Ayplug){
        if(entry.role==Role::Instrument && target<devices::Master)ay->attach(entry,target);
        else if(entry.role==Role::Effect)ay->attachEffect(entry,target,anchor,replace);
        return;
    }
    if(target>=devices::Master && entry.device!=Device::Insert)return;
    if(entry.device==Device::Vst3){
        if(anchor || replace || !pluginEntry(entry))return;
        const bool effect=entry.role==Role::Effect;
        if(effect && song.rack.instruments[target].midiPort){
            error("MIDI Out sends notes only. Add effects to the receiving audio track.");
            return;
        }
        if(effect&&!channelVisible(song,target)){error("Add an instrument track first.");return;}
        const auto& channel=song.tracks[target];
        if(effect && channel.ay.binding){error("Use Mixer tools on AyPlug instrument tracks.");return;}
        const auto& prior=effect?channel.externalFx.source.binding:channel.external.binding;
        const bool keep=prior&&relink;
        if(keep&&!entry.vstClass.isEmpty()&&entry.vstClass.toStdString()!=prior->classId){
            error("Select the original plug-in class to restore this patch.");return;
        }
        const auto verb=keep?"Relink":(prior||(!effect&&channelVisible(song,target)))?"Replace":"Load";
        const auto dest=channelVisible(song,target)?channelName(song,target):QString("Track %1").arg(target+1);
        QMessageBox prompt(QMessageBox::Question,"VST3",{},QMessageBox::Yes|QMessageBox::Cancel,this);
        prompt.setObjectName("vstTrust");
        prompt.setTextFormat(Qt::PlainText);
        prompt.setText(QString("%1 %2 as %3 on %4?").arg(verb,entry.name,effect?"an effect":"an instrument",dest));
        prompt.setInformativeText(QString("%1\n\nOnly load plug-ins you trust. Native code runs in a separate process, not a sandbox.")
                              .arg(QDir::toNativeSeparators(entry.location)));
        prompt.setDefaultButton(QMessageBox::Cancel);
        prompt.button(QMessageBox::Yes)->setText(verb);
        if(prompt.exec()!=QMessageBox::Yes)return;
        if(effect)attachVstFx(target,entry.location,entry.vstClass,!keep);
        else attachVst(target,entry.location,entry.vstClass,!keep,entry.name);
        return;
    }
    if(entry.device==Device::Insert){
        auto* effect=devices::describeFx(entry.key.toStdString());
        if(!effect || (effect->latencyFrames && effect->type!=devices::Fx::Neptunia))return;
        if(target<devices::Master && song.rack.instruments[target].midiPort){
            error("MIDI Out sends notes only. Add effects to the receiving audio track.");
            return;
        }
        auto& fx=song.rack.bus[target];
        if(anchor&&!fx.find(anchor))return;
        auto before=song;
        int id=replace?fx.replace(anchor,effect->type):fx.insert(anchor?fx.index(anchor):fx.count,effect->type);
        if(!id){status->setText("Cannot insert another effect on this channel.");return;}
        if(!commit(before))return;
        mixer->inspect(target,id);
        if(effect->type==devices::Fx::Neptunia)editEffect(target,id);
        if(mode!=View::Mixer)status->setText(entry.name+"  →  "+channelName(song,target));
        return;
    }
    const auto request=++libraryTicket[target];
    if(entry.device==Device::Kinu){
        auto& current=song.rack.instruments[target];
        if(!current.enabled||!current.kinu||song.tracks[target].external.binding){
            auto before=song;
            if(!current.kinu){song.orphanSource(target);current={};current.kinu.emplace();}
            current.enabled=true;
            song.tracks[target].external={};song.tracks[target].ay={};
            activateTrack(target,entry.name);
            if(!commit(before))return;
        }
        sound.stopPreview();
        if(track!=target)select(target,slot);
        mixer->inspect(target);editKinu(target);
        return;
    }
    if(entry.device==Device::MidiOut){
        for(const auto& clip:song.tracks[target].clips)for(const auto& note:clip.notes)
            if(note.slideNote || note.fine || note.pan || !note.slides.empty()){
                error("MIDI Out needs plain notes. Reset slides, pan and fine tuning first.");return;
            }
        auto before=song;
        auto& current=song.rack.instruments[target];
        if(!current.midiPort){
            song.orphanSource(target);
            auto& channel=song.tracks[target];
            channel.external={};channel.externalFx={};channel.sample={};channel.ay={};
            current=devices::Instrument::midiOut(1);
            activateTrack(target,entry.name);
            if(!commit(before))return;
        }
        sound.stopPreview();
        sound.stopAudition();
        if(track!=target)select(target,slot);
        mixer->inspect(target);
        return;
    }
    // The chosen file may still be decoding after a project switch or
    // another edit. Never let a stale request overwrite a newer source.
    auto finish=[this,request,target,entry,audioTick,old=song.rack.instruments[target],sample=song.tracks[target].sample,ext=song.tracks[target].external,nativeSource=song.tracks[target].ay](SoundSource result){
        if(request!=libraryTicket[target])return;
        auto& current=song.rack.instruments[target];
        if(current!=old||song.tracks[target].sample!=sample||song.tracks[target].external!=ext || song.tracks[target].ay!=nativeSource){
            status->setText("The instrument changed while loading. Pick the sound again.");return;
        }
        if(!result.error.isEmpty()){error("Cannot load "+entry.name+": "+result.error);return;}
        if(result.wave && (audioTick>=0 || song.tracks[target].isAudio())){
            if(audioTick>=0 && song.tracks[target].active && !song.tracks[target].isAudio()){
                status->setText("That track is in use. Drop the WAV on an empty row.");return;
            }
            placeAudio(*this,target,result.wave,entry.name,audioTick);
            return;
        }
        auto before=song;
        song.orphanSource(target);
        auto& sourceSample=song.tracks[target].sample;
        song.tracks[target].external={};song.tracks[target].ay={};
        if(result.wave){
            const int root=sampleRoot(before.tracks[target],target);
            sourceSample={result.wave,root};
            if(current.midiPort)current={};
            current.enabled=false;
        }else if(result.font){
            const auto& patch=result.font->presets().front();
            current={true,result.font,patch.bank,patch.program};
        }else{
            current={};sourceSample={};
            song.tracks[target].generator=entry.key=="drums"?0:entry.key=="bass"?1:entry.key=="lead"?2:-1;
        }
        activateTrack(target,entry.key=="native"?QString():entry.name);
        if(before!=song&&!commit(before)){
            status->setText("Cannot switch this track: check slide notes and expression.");return;
        }
        sound.stopPreview();
        if(track!=target)select(target,slot);
        mixer->inspect(target);
        // A newly activated channel is already named and selected. Don't
        // cover the arrangement with a redundant "Lead → Lead" toast.
        const auto title=channelName(song,target);
        if(mode!=View::Mixer&&before.tracks[target].active&&entry.name!=title)
            status->setText(entry.name+"  →  "+title);
    };
    if(entry.device==Device::Native){finish({});return;}
    auto task=new QFutureWatcher<SoundSource>(this);
    connect(task,&QFutureWatcher<SoundSource>::finished,this,[task,finish]{
        task->deleteLater();finish(task->result());
    });
    task->setFuture(QtConcurrent::run([entry]{return decode(entry);}));
}
} // namespace ui
