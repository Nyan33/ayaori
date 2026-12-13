// SPDX-License-Identifier: GPL-3.0-only
#include "catalog_view.hpp"
#include "window.hpp"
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
        if(e.device==Device::Wave)return {readWav(pathOf(e.location)),{},{}};
        if(e.device==Device::Factory)return {{},devices::SoundFont::parse(devices::factoryBank()),{}};
        if(e.device==Device::Font)return {{},devices::SoundFont::load(pathOf(e.location)),{}};
        if(e.device==Device::Native)return {};
        return {{},{},"Unsupported sound source."};
    }catch(const std::exception& ex){return {{},{},QString::fromUtf8(ex.what())};}
}
}
void Window::picker(bool effects,int target,int anchor,bool replace){
    if(target<0||target>3||(!effects&&target==3))return;
    auto d=new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);d->setObjectName(effects?"fxCatalog":"instrumentCatalog");
    auto title=effects?(replace?"Replace FX":"Add FX"):"Add Instrument";
    d->setWindowTitle(QString("%1  ·  %2").arg(title,trackName[target]));
    auto layout=column(d,7,5);
    auto top=row(bar(layout,32),7,4);
    label(top,title,ink,15,true);top->addStretch();
    label(top,trackName[target],trackColor[target],14,true);
    auto panel=new CatalogView(*this,effects?CatalogUse::Effect:CatalogUse::Instrument,target,replace);
    layout->addWidget(panel,1);
    if(target<3 && !replace){
        auto* local=new QPushButton(effects?"Load VST3 effect…":"Load VST3 instrument…",d);
        layout->addWidget(local);
        connect(local,&QPushButton::clicked,this,[this,d,effects,target]{
            d->accept();if(effects)chooseVstFx(target);else chooseVst(target);
        });
    }
    panel->choose=[this,d,anchor,replace](Entry entry,int bus){
        d->accept();install(entry,bus,anchor,replace);
    };
    d->resize(364,prefs.touch?500:365);d->open();panel->focusSearch();
}
void Window::install(const Entry& entry,int target,int anchor,bool replace){
    if(target<0||target>3||!entry.available())return;
    if(entry.device==Device::Insert){
        auto* effect=devices::describeFx(entry.key.toStdString());
        if(!effect||effect->latencyFrames)return;
        auto& fx=song.rack.bus[target];
        if(anchor&&!fx.find(anchor))return;
        auto before=song;
        int id=replace?fx.replace(anchor,effect->type):fx.insert(anchor?fx.index(anchor):fx.count,effect->type);
        if(!id){status->setText("Cannot insert another effect on this channel.");return;}
        if(!commit(before))return;
        mixer->inspect(target,id);
        status->setText(entry.name+"  →  "+trackName[target]+"     •     F9 to edit the chain");
        return;
    }
    if(target==3)return;
    const auto request=++libraryTicket[target];
    if(entry.device==Device::Kinu){
        auto& current=song.rack.instruments[target];
        if(!current.enabled||!current.kinu||song.tracks[target].external.binding){
            auto before=song;
            if(!current.kinu){current={};current.kinu.emplace();}
            current.enabled=true;
            song.tracks[target].external={};
            if(!commit(before))return;
        }
        sound.stopPreview();mixer->inspect(target);editKinu(target);
        return;
    }
    if(entry.device!=Device::Wave){
        for(const auto& lane:song.automation)if(lane.target.owner==target+1&&isKinu(lane.target.param)){
            status->setText("Remove Kinu clips in F8 before replacing the synth. Bypass keeps the clips.");return;
        }
    }
    // The chosen file may still be decoding after a project switch or
    // another edit. Never let a stale request overwrite a newer source.
    auto finish=[this,request,target,entry,old=song.rack.instruments[target],sample=song.tracks[target].sample,ext=song.tracks[target].external](SoundSource result){
        if(request!=libraryTicket[target])return;
        auto& current=song.rack.instruments[target];
        if(current!=old||song.tracks[target].sample!=sample||song.tracks[target].external!=ext){
            status->setText("The instrument changed while loading. Pick the sound again.");return;
        }
        if(!result.error.isEmpty()){status->setText("Cannot load "+entry.name+": "+result.error);return;}
        auto before=song;
        auto& slot=song.tracks[target].sample;
        song.tracks[target].external={};
        if(result.wave){
            constexpr int root[]{36,41,60};
            slot={result.wave,root[target]};current.enabled=false;
        }else if(result.font){
            const auto& patch=result.font->presets().front();
            current={true,result.font,patch.bank,patch.program};
        }else{current={};slot={};}
        if(before!=song&&!commit(before)){
            status->setText("Cannot switch this track: check slide notes and expression.");return;
        }
        sound.stopPreview();mixer->inspect(target);
        status->setText(entry.name+"  →  "+trackName[target]+"     •     F9 to inspect the instrument");
    };
    if(entry.device==Device::Native){finish({});return;}
    status->setText("Loading "+entry.name+"…");
    auto task=new QFutureWatcher<SoundSource>(this);
    connect(task,&QFutureWatcher<SoundSource>::finished,this,[task,finish]{
        task->deleteLater();finish(task->result());
    });
    task->setFuture(QtConcurrent::run([entry]{return decode(entry);}));
}
} // namespace ui
