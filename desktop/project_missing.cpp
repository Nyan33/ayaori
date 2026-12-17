// SPDX-License-Identifier: GPL-3.0-only
#include "project_browser.hpp"
#include "project_files.hpp"
#include "window.hpp"
#include "ay_host.hpp"
#include "channels.hpp"
#include "library.hpp"
#include "sheet_controls.hpp"
#include "vst_identity.hpp"
#include "discovery_vst3.hpp"
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QPointer>
#include <QScreen>
#include <QTreeWidget>
#include <algorithm>

namespace ui {
namespace {
enum class Kind { Audio, SoundFont, Bank, Instrument, Effect, Vst, VstFx };
struct Missing {
    Kind kind;
    int bus;
    QString type,name,location;
    SamplePtr audio{};
    int slot=0;
    QString pin{};
    bool operator==(const Missing&) const=default;
};
using Problems=std::vector<Missing>;
bool unavailable(const Window& w,const std::shared_ptr<const VstBinding>& source){
    // Approval is per processor and binary, not a row number. During load
    // the render slots can still describe the previously open project.
    return source && !w.trustedVst.contains(approvalKey(*source));
}
const devices::Neptunia* offlineFx(const Window& w,const devices::Slot& slot){
    const auto* fx=std::get_if<devices::Neptunia>(&slot.settings);
    return fx && !fx->binarySha.empty() && !w.ay->effectReady(fx->binarySha)?fx:nullptr;
}
QString pluginName(const Window& w,const VstBinding& binding){
    const auto key=QString::fromStdString(binding.classId);
    for(int i=0;i<w.library->rowCount();++i){
        auto* e=w.library->entry(i);
        if(e && e->device==Device::Vst3 && e->vstClass==key)return e->name;
    }
    return "Class "+key.left(8)+"…";
}
Problems missing(const Window& w){
    Problems out;
    for(const auto& take:assets::recordings(w.song)){
        const auto& src=take.source->source;
        if(!src.missing)continue;
        auto name=QString::fromStdString(src.label);
        if(name.isEmpty())name=QFileInfo(QString::fromStdString(src.path)).fileName();
        if(name.isEmpty())name=QString::fromStdString(take.label);
        if(name.isEmpty())name="Recording";
        const int n=take.clips+take.samplers;
        out.push_back({Kind::Audio,-1,"WAV",name,n?QString("%1 reference%2").arg(n).arg(n==1?"":"s"):"Unused",take.source});
    }
    for(int t=0;t<devices::BusCount;++t){
        if(!channelVisible(w.song,t))continue;
        const auto where=channelName(w.song,t);
        const auto& bus=w.song.rack.bus[t];
        for(int i=0;i<bus.count;++i){
            const auto& slot=bus.entries[i];
            if(auto* fx=offlineFx(w,slot))
                out.push_back({Kind::Effect,t,"AyPlug FX","Neptunia",where+" · "+QString::number(bus.row(i)+1),{},slot.id,QString::fromStdString(fx->binarySha)});
        }
        if(t>=MaxTracks)continue;
        const auto& track=w.song.tracks[t];
        if(w.missingSoundFont(t)){
            const auto& font=w.song.rack.instruments[t].font;
            const auto pin=QString::fromStdString(font->digest());
            const auto prior=std::find_if(out.begin(),out.end(),[&](const Missing& row){return row.kind==Kind::SoundFont && row.pin==pin;});
            if(prior!=out.end())prior->location+=", "+where;
            else {
                const auto& inst=w.song.rack.instruments[t];
                auto label=QFileInfo(w.linkedProjectFiles.value("S:"+pin)).fileName();
                if(label.isEmpty())label=QString("Bank %1 · Program %2").arg(inst.bank).arg(inst.program);
                out.push_back({Kind::SoundFont,t,"SF2",label+" · "+pin.left(8),where,{},0,pin});
            }
        }
        if(const auto& b=track.ay.binding){
            const auto name=QString::fromStdString(b->id);
            if(!w.ay->hasProcessor(t))
                out.push_back({Kind::Instrument,t,"AyPlug",name,where});
            if(w.missingBank(t)){
                const bool ivory=b->id==native::IvoryId;
                auto label=ivory?QFileInfo(w.linkedProjectFiles.value(project::ivoryKey(b->bankSha))).fileName():QString();
                if(label.isEmpty())label=ivory?"Ivory Cart":native::bankTitle(b->id);
                out.push_back({Kind::Bank,t,ivory?"SF2":"Bank",label+" · "+QString::fromStdString(b->bankSha.substr(0,8)),where});
            }
        }
        if(unavailable(w,track.external.binding))
            out.push_back({Kind::Vst,t,"VST3",pluginName(w,*track.external.binding),where});
        if(unavailable(w,track.externalFx.source.binding))
            out.push_back({Kind::VstFx,t,"VST3 FX",pluginName(w,*track.externalFx.source.binding),where});
    }
    return out;
}
struct Sheet final:QDialog {
    Window& w;
    Problems rows;
    QTreeWidget* tree;
    SheetKey* locate;
    QLabel *hint,*heading;
    explicit Sheet(Window& owner):QDialog(&owner),w(owner){
        setObjectName("missingAssets");setWindowTitle("Missing files and plug-ins");
        setAttribute(Qt::WA_DeleteOnClose);
        // Retire this sheet immediately, even when replacing a project in
        // the same event turn before deferred widget destruction runs.
        connect(this,&QDialog::finished,this,[this]{setObjectName({});});
        auto* box=column(this,16,10);
        heading=label(box,{},ink,17,true);
        auto* info=label(box,"The project is open. Your clips, notes and plug-in settings are preserved.",dim,12);
        info->setWordWrap(true);
        tree=new QTreeWidget;tree->setObjectName("missingItems");
        tree->setAccessibleName("Missing files and plug-ins");
        tree->setColumnCount(3);tree->setHeaderLabels({"Type","File or plug-in","Used by"});
        tree->setRootIsDecorated(false);tree->setUniformRowHeights(true);
        tree->setSelectionMode(QAbstractItemView::SingleSelection);
        tree->setTextElideMode(Qt::ElideMiddle);tree->setFont(type(13));
        tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tree->header()->setStretchLastSection(false);
        tree->header()->setSectionResizeMode(1,QHeaderView::Stretch);
        tree->header()->resizeSection(0,98);tree->header()->resizeSection(2,150);
        tree->setStyleSheet(QString("QTreeView::item { min-height:%1px; }").arg(w.prefs.touch?44:32));
        box->addWidget(tree,1);
        hint=label(box,{},dim,12);hint->setWordWrap(true);hint->setMinimumHeight(36);
        auto* actions=new QDialogButtonBox;box->addWidget(actions);
        auto* later=sheetKey(actions,"Continue",QDialogButtonBox::RejectRole);
        locate=sheetKey(actions,"Locate…",QDialogButtonBox::ActionRole);
        locate->primary=true;locate->setObjectName("relinkMissing");
        for(auto* key:{later,locate})key->setMinimumSize(118,w.prefs.touch?44:34);
        connect(actions,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(tree,&QTreeWidget::currentItemChanged,this,[this]{describe();});
        connect(tree,&QTreeWidget::itemActivated,this,[this]{linkCurrent();});
        connect(locate,&QPushButton::clicked,this,[this]{linkCurrent();});
    }
    int index()const{return tree->indexOfTopLevelItem(tree->currentItem());}
    void selectRecording(const SamplePtr& item){
        for(int i=0;i<int(rows.size());++i){
            if(rows[i].kind!=Kind::Audio || !assets::sameSource(item,rows[i].audio))continue;
            tree->setCurrentItem(tree->topLevelItem(i));
            tree->scrollToItem(tree->currentItem());tree->setFocus();
            return;
        }
    }
    void describe(){
        const int i=index();
        const bool ok=i>=0 && i<int(rows.size());
        locate->setEnabled(ok);
        if(!ok)return;
        const auto& item=rows[i];
        const bool blocked=item.kind==Kind::Bank && !w.ay->hasProcessor(item.bus);
        const bool file=item.kind==Kind::Audio || item.kind==Kind::SoundFont || item.kind==Kind::Bank;
        hint->setText(blocked?"Relink the instrument first, then choose its original bank.":
            file?"Choose the original file. Studio checks its contents before restoring all matching references.":
                 "Relink a trusted local installation. Opening a project cannot grant permission to run a plug-in.");
        locate->setText(file?"Locate…":"Relink…");
        locate->setEnabled(!blocked);
    }
    void updateRows(Problems items){
        if(items.empty()){close();return;}
        if(items==rows){describe();return;}
        const int prior=index();
        int at=std::clamp(prior,0,int(items.size())-1);
        if(prior>=0 && prior<int(rows.size())){
            auto match=std::find(items.begin(),items.end(),rows[prior]);
            if(match!=items.end())at=int(match-items.begin());
        }
        rows=std::move(items);
        heading->setText(QString("%1 missing item%2").arg(rows.size()).arg(rows.size()==1?"":"s"));
        {
            QSignalBlocker block(tree);tree->clear();
            for(auto& row:rows){
                auto* item=new QTreeWidgetItem(tree,{row.type,row.name,row.location});
                item->setForeground(0,deck.lightness()>127?QColor("#b1212c"):red);
                for(int c=0;c<3;++c)item->setToolTip(c,item->text(c).toHtmlEscaped());
            }
            tree->setCurrentItem(tree->topLevelItem(at));
        }
        describe();
    }
    void linkCurrent(){
        const int i=index();
        if(!locate->isEnabled() || i<0 || i>=int(rows.size()))return;
        const auto row=rows[i]; // modal dialogs and publish() can refresh the list
        auto current=missing(w);
        if(current!=rows){updateRows(std::move(current));return;}
        QPointer<Sheet> self=this;
        const auto epoch=w.projectEpoch;
        auto valid=[self,epoch,row]{
            if(!self || !self->isVisible() || self->w.projectEpoch!=epoch)return false;
            const auto now=missing(self->w);
            return std::find(now.begin(),now.end(),row)!=now.end();
        };
        auto flags=QFileDialog::DontResolveSymlinks | (w.testing?QFileDialog::DontUseNativeDialog:QFileDialog::Options{});
        const auto home=QFileInfo(w.file).absolutePath();
        switch(row.kind){
            case Kind::Audio:
            case Kind::SoundFont:{
                const bool wav=row.kind==Kind::Audio;
                const auto path=QFileDialog::getOpenFileName(this,wav?"Locate recording":"Locate SoundFont",home,
                    wav?"Wave audio (*.wav *.WAV)":"SoundFont 2 (*.sf2 *.SF2)",nullptr,flags);
                if(path.isEmpty() || !valid())return;
                if(wav)w.relinkAudio(row.audio,path);
                else w.relinkSoundFont(row.bus,path);
                break;
            }
            case Kind::Bank:w.ay->chooseBank(row.bus,true,this);break;
            case Kind::Instrument:w.ay->relink(row.bus);break;
            case Kind::Vst:w.chooseVst(row.bus);break;
            case Kind::VstFx:w.chooseVstFx(row.bus);break;
            case Kind::Effect:{
                // Never replace a missing effect with a fresh slot. Trust
                // only its original binary and keep the exact saved state.
                Entry e;
                e.device=Device::Ayplug;e.role=Role::Effect;
                e.ayId="org.ayaori.neptunia";e.ayPin=row.pin;
                e.location=QFileDialog::getExistingDirectory(this,"Locate Neptunia · choose its .ayplug folder",home,flags);
                if(e.location.isEmpty() || !valid())return;
                w.ay->attachEffect(e,row.bus,row.slot,true);
                w.sync();break;
            }
        }
        if(self && self->isVisible())self->updateRows(missing(self->w));
    }
};
Sheet* sheet(Window& w){
    return dynamic_cast<Sheet*>(w.findChild<QDialog*>("missingAssets",Qt::FindDirectChildrenOnly));
}
void present(Window& w,bool automatic){
    auto rows=missing(w);
    auto* active=sheet(w);
    if(rows.empty()){
        if(active)active->close();
        if(!automatic)w.status->setText("No missing files or plug-ins.");
        return;
    }
    if(!active){
        active=new Sheet(w);
        const auto size=QSize(570,308+std::min<int>(rows.size(),5)*(w.prefs.touch?44:32));
        active->resize(size.boundedTo(w.screen()->availableSize()-QSize(28,66)));
    }
    active->updateRows(std::move(rows));
    active->show();
    if(!automatic){active->raise();active->activateWindow();}
}
}
void recheckLocalVstFiles(Window& w){
    // Session approval can outlive an installation. Inspect only a previously
    // approved path, once on document open. A bundle directory alone is not
    // a processor. No module is loaded and no trust is granted by this check.
    QHash<QString,bool> present;
    auto check=[&](const std::shared_ptr<const VstBinding>& source,Window::ExternalSlot& slot){
        if(!source)return;
        const auto key=approvalKey(*source);
        const auto path=w.trustedVst.value(key);
        if(!path.isEmpty() && !present.contains(path)){
            qint64 metadataBudget=0;
            const auto entries=vst3Candidates({},QFileInfo(path),true,metadataBudget);
            present.insert(path,!entries.empty() && entries.front().available());
        }
        if(!path.isEmpty() && present.value(path))return;
        w.trustedVst.remove(key);
        slot.audio.reset();slot.source.reset();slot.selectedBundle.clear();
    };
    for(int t=0;t<MaxTracks;++t){
        const auto& track=w.song.tracks[t];
        check(track.external.binding,w.vstSlots[t]);
        check(track.externalFx.source.binding,w.vstFxSlots[t]);
    }
}
void Window::showMissingAssets(){present(*this,false);}
void locateRecording(Window& w,const SamplePtr& item){
    w.showMissingAssets();
    if(auto* active=sheet(w))active->selectRecording(item);
}
void syncMissingAssets(Window& w,bool onLoad){
    if(onLoad)present(w,true);
    else if(auto* active=sheet(w))active->updateRows(missing(w));
}
bool Window::missingTrack(int t) const{
    if(t<0 || t>=devices::BusCount || !channelVisible(song,t))return false;
    if(t<MaxTracks){
        const auto& tr=song.tracks[t];
        if(ay->missing(t) || missingBank(t) || missingSoundFont(t) ||
           unavailable(*this,tr.external.binding) || unavailable(*this,tr.externalFx.source.binding))return true;
        if(tr.sample.data && tr.sample.data->source.missing)return true;
        for(auto& sample:tr.extraAudio)if(sample.data->source.missing)return true;
    }
    const auto& bus=song.rack.bus[t];
    for(int i=0;i<bus.count;++i)if(offlineFx(*this,bus.entries[i]))return true;
    return false;
}
}
