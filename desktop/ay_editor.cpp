// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "ay_host.hpp"
#include "kinu_factory.hpp"
#include "aycheck_editor_state_v1.h"
#include "window.hpp"
#include "capture_bar.hpp"
#include "ay_editor_media_v1.h"
#include "aycheck_editor_bank_v1.h"
#include <cmath>
#include <QStackedWidget>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLibrary>
#include <QApplication>
#include <QPointer>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <cstring>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ui::native {
namespace {
uint64_t editorIdentity(){
    static std::atomic_uint64_t next{1};
    return next.fetch_add(1,std::memory_order_relaxed);
}
void boundedUtf8(char* dest,size_t capacity,const QString& value){
    auto bytes=value.toUtf8();
    auto limit=std::min(size_t(bytes.size()),capacity-1);
    // Do not cut off a multibyte text character at the ABI boundary.
    while(limit>0 && limit<size_t(bytes.size()) && (uint8_t(bytes[qsizetype(limit)])&0xc0)==0x80)--limit;
    std::memset(dest,0,capacity);
    std::memcpy(dest,bytes.constData(),limit);
}
struct Editor final:Panel,std::enable_shared_from_this<Editor> {
    Host& owner;
    QPointer<Host> lifetime;
    int track;
    Code code;
    std::unique_ptr<sdk::Instance> controls;
    Media catalog;
    kinu::Index factorySounds;
    std::string expectedBank;
    const uint64_t instance=editorIdentity();
    uint64_t revision=1;
    AyEditorMediaV1 mediaBridge{};
    AyEditorBankV1 bankBridge{};
    std::weak_ptr<const AyBinding> observedBinding;
    uint64_t bankRevision=1;
    bool bankBusy=false;
    QPointer<QPushButton> bankButton,loadButton,saveButton,factoryButton;
    QPointer<QLabel> bankLabel;
    QPointer<QWidget> parameterPage;
    sdk::State current;
    // AyEditorHostV1 callbacks belong to the UI thread. A companion's
    // worker must never touch Qt state or steal a pending capture.
    const std::thread::id uiThread=std::this_thread::get_id();
    uint32_t gesture=0;
    float startValue=0;
    bool closing=false;
    uint64_t armAtBegin=0;
    CaptureBar* capture=nullptr;
    QTimer* companionWatch=nullptr;
    QPointer<QStackedWidget> dock;
    QPointer<QDialog> generic;
    QMap<uint32_t,QWidget*> widgets;
#ifndef _WIN32
    std::unique_ptr<QTemporaryDir> privateDir;
#endif
    QLibrary library;
    const AyEditorV1* api=nullptr;
    void* handle=nullptr;
    AyEditorHostV1 bridge{};
    AyEditorStateV1 stateBridge{};
    bool stateBusy=false;

    Editor(Host& h,int t,Code c,const AyBinding& b)
        :owner(h),lifetime(&h),track(t),code(std::move(c)){
        sync(b);
        if(!code->pkg.editor.isEmpty()){
            try{loadCompanion();companionHeader();return;}
            catch(const std::exception&){
                if(handle){api->close(handle);api->destroy(handle);handle=nullptr;}
                delete generic.data();generic.clear();capture=nullptr;companionWatch=nullptr;
                owner.w.status->setText("Editor unavailable. Showing instrument parameters.");
            }
        }
        fallback();
    }
    ~Editor() override{
        // A focused line edit may emit editingFinished while its parent
        // is torn down. It must not write into a replacement track.
        closing=true;
        if(generic)for(auto* field:widgets)field->blockSignals(true);
        undock();
        delete generic.data();generic.clear();
        if(handle){api->close(handle);api->destroy(handle);}
        if(lifetime)owner.endPreview(track);
    }
    void sync(const AyBinding& b) override{
        const auto incoming=owner.bank(track);
        const auto& binding=owner.w.song.tracks[track].ay.binding;
        const bool changedMedia=!controls || incoming!=catalog || expectedBank!=b.bankSha;
        if(changedMedia || observedBinding.lock()!=binding){
            observedBinding=binding;
            if(!++bankRevision)++bankRevision;
        }
        if(changedMedia){
            auto replacement=std::make_unique<sdk::Instance>(*code->module,Rate);
            // A missing bank is NOT the factory patch. The editor remains
            // open for relink, but must not overwrite the unbound state.
            if(incoming || b.bankSha.empty())
                code->restore(*replacement,b,incoming?incoming->bytes:sdk::BankPtr{});
            controls=std::move(replacement);
            catalog=incoming;expectedBank=b.bankSha;
            if(!++revision)++revision;
            if(capture)capture->cancel();
        }else{
            if(current==b.state)return;
            if(!missingBank() && !controls->load(b.state))throw std::runtime_error("Instrument rejected saved parameters");
        }
        current=b.state;gesture=0;restoreFields();refreshBankControls();
    }
    bool missingBank() const{return !expectedBank.empty() && !catalog;}
    void refreshBankControls(){
        if(capture)capture->setEnabled(!missingBank());
        if(parameterPage)parameterPage->setEnabled(!missingBank());
        if(loadButton)loadButton->setEnabled(!missingBank());
        if(factoryButton)factoryButton->setEnabled(!missingBank());
        if(saveButton)saveButton->setEnabled(!missingBank());
        if(!bankButton || !bankLabel)return;
        bankButton->setText((missingBank()?"Relink ":"Open ")+bankTitle(code->module->metadata().id)+"…");
        const bool isKinu=code->module->metadata().id==KinuId;
        auto label=catalog?catalog->label:missingBank()?"Missing · "+QString::fromStdString(expectedBank.substr(0,8)):
                           isKinu?"Factory patch":"No bank loaded";
        if(isKinu && catalog){
            const auto title=kinu::patchName(factorySounds,expectedBank);
            label=title.isEmpty()?QStringLiteral("Custom patch"):title;
        }
        bankLabel->setText(label);
        bankLabel->setToolTip(QString::fromStdString(expectedBank));
    }
    void restoreFields(){
        for(auto it=widgets.begin();it!=widgets.end();++it){
            QSignalBlocker noEvents(it.value());
            const auto v=controls->get(it.key());
            if(auto* spin=qobject_cast<QDoubleSpinBox*>(it.value()))spin->setValue(v);
            else if(auto* combo=qobject_cast<QComboBox*>(it.value()))
                combo->setCurrentIndex(int(v)-combo->property("base").toInt());
        }
    }
    void present() override{
        if(handle){
            // The plug-in owns its native top-level. Never reparent its
            // HWND or show another top-level to host two Studio buttons.
            if(!api->show(handle)){
                undock();throw std::runtime_error("Editor could not be opened");
            }
            if(dock->indexOf(generic)<0)dock->addWidget(generic);
            owner.syncCaptureSource();companionWatch->start();
            return;
        }
        // A track may have been renamed while its saved editor stayed open.
        generic->setWindowTitle(code->pkg.name+" · "+owner.w.trackTitle(track));
        generic->showNormal();generic->raise();generic->activateWindow();
    }
    void armAutomation() override {if(capture)capture->armNext();}
    bool available() const{
        return !closing && capture && capture->armed() && (!handle || (owner.captureTarget()==track && api->visible(handle)));
    }
    std::optional<ControlInfo> info(uint32_t id,float value) const{
        const auto& binding=owner.w.song.tracks[track].ay.binding;
        const auto& api=controls->api();
        if(binding)for(uint32_t i=0;i<api.parameter_count;++i)
            if(api.parameters[i].id==id)return parameterInfo(api.parameters[i],*binding,value);
        return {};
    }
    void submit(uint32_t id,ControlInfo control,bool touched=false){
        capture->cancel();
        const auto source=owner.w.song.tracks[track].ay.binding;
        // Never mutate the song while a companion is inside its edit
        // callback. The bar is destroyed on replacement, even for an
        // identical package; a late completion cannot target the new one.
        auto ticket=capture->generation();
        QTimer::singleShot(0,capture,[this,id,source,ticket,touched,control=std::move(control)]{
            if(closing || ticket!=capture->generation() || !capture->isVisible() || (handle && (owner.captureTarget()!=track || !api->visible(handle))) ||
               !source || source!=owner.w.song.tracks[track].ay.binding)return;
            const auto key=ControlKey::make(track,DeviceKind::AyInstrument,id);
            const auto target=controlTarget(key,control.steps>0);
            if(!touched && owner.w.song.find(target))owner.w.placeAutomation(target);
            else owner.w.captureParameter(key,control);
        });
    }
    void setupCapture(QVBoxLayout* box){
        capture=new CaptureBar(generic.data(),owner.w.prefs.touch);
        box->addWidget(capture);
        const auto& api=controls->api();
        for(uint32_t i=0;i<api.parameter_count;++i){
            const auto& p=api.parameters[i];
            if(!info(p.id,controls->get(p.id)))continue;
            const auto group=QString::fromUtf8(p.group);
            auto text=group.isEmpty()?QString():group+"  ·  ";
            text+=QString::fromUtf8(p.name);
            capture->add(p.id,text,[this,id=p.id]{
                if(auto entry=info(id,controls->get(id)))submit(id,*entry);
            });
        }
        capture->seal();
    }
    void undock(){
        if(!dock || !generic)return;
        const int index=dock->indexOf(generic);
        if(index<0)return;
        capture->cancel();companionWatch->stop();
        dock->removeWidget(generic);generic->hide();
        owner.syncCaptureSource();
    }
    void companionHeader(){
        auto& studio=owner.w;
        dock=owner.captureStack;
        if(!dock){
            auto* strip=new QWidget(&studio);strip->hide();
            auto* row=new QHBoxLayout(strip);row->setContentsMargins(6,0,0,0);
            auto* source=new QLabel(strip);
            source->setObjectName("ayCaptureSource");
            source->setAccessibleName("Selected instrument editor");
            source->setTextFormat(Qt::PlainText);
            source->setMinimumWidth(1);source->setMaximumWidth(235);
            source->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            row->addWidget(source,1);
            dock=new QStackedWidget(strip);dock->setObjectName("ayCaptureStack");
            row->addWidget(dock,1);
            owner.captureStack=dock;
            auto* column=static_cast<QVBoxLayout*>(studio.layout());
            column->insertWidget(column->indexOf(studio.body),strip);
        }
        generic=new QDialog(dock.data());
        generic->setWindowFlags(Qt::Widget);
        generic->setObjectName("ayAutomation");
        generic->setProperty("ayTrack",track);
        generic->setProperty("ayPluginName",code->pkg.name);
        generic->setWindowTitle(QString("%1 · %2 · %3").arg(track+1).arg(studio.trackTitle(track),code->pkg.name));
        auto* layout=new QVBoxLayout(generic.data());layout->setContentsMargins(0,0,0,0);
        setupCapture(layout);
        companionWatch=new QTimer(generic.data());companionWatch->setInterval(120);
        QObject::connect(companionWatch,&QTimer::timeout,generic.data(),[this]{
            if(!api->visible(handle))undock();
            else owner.syncCaptureSource();
        });
    }
    bool commit(uint32_t param,float value,bool fromEditor=false){
        if(closing || missingBank() || bankBusy || stateBusy)return false;
        // Escape, editor closure or arming a different instance while the
        // knob is still down must not turn a cancelled capture into a write.
        if(fromEditor && armAtBegin && (!available() || armAtBegin!=capture->generation()))
            return controls->load(current);
        const auto old=fromEditor?startValue:controls->get(param);
        if(!controls->set(param,value))return false;
        if(available() && (!fromEditor || armAtBegin==capture->generation()) && old!=controls->get(param)){
            if(auto control=info(param,controls->get(param))){
                // Capture must be a single undoable edit, and not change
                // the preset heard before the beginning of the new clip.
                if(!controls->load(current))return false;
                restoreFields();submit(param,*control,true);return true;
            }
            capture->unsupported();
        }
        auto previous=current;
        current=controls->save();
        if(owner.apply(track,current))return true;
        current=std::move(previous);controls->load(current);return false;
    }
    void fallback(){
        if(code->module->metadata().id==KinuId)factorySounds=kinu::index(factoryFolder(code->pkg.path));
        generic=new QDialog(&owner.w,Qt::Window|Qt::WindowTitleHint|Qt::WindowSystemMenuHint|
            Qt::WindowCloseButtonHint|Qt::WindowMaximizeButtonHint|Qt::WindowMinimizeButtonHint);
        generic->setObjectName("ayParameters");
        generic->setWindowTitle(code->pkg.name+" · "+owner.w.trackTitle(track));
        auto* root=new QVBoxLayout(generic.data());setupCapture(root);
        if(code->acceptsMedia()){
            auto* row=new QHBoxLayout;root->addLayout(row);
            bankButton=new QPushButton;bankButton->setObjectName("ayChooseBank");row->addWidget(bankButton);
            bankLabel=new QLabel;bankLabel->setObjectName("ayBankStatus");
            bankLabel->setTextFormat(Qt::PlainText);bankLabel->setWordWrap(true);row->addWidget(bankLabel,1);
            QObject::connect(bankButton.data(),&QPushButton::clicked,generic.data(),[this]{
                auto lease=weak_from_this().lock();
                if(!lease || bankBusy || closing || !lifetime)return;
                owner.chooseBank(track,missingBank(),generic.data());
            });
        }
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);root->addWidget(scroll);
        auto* page=new QWidget;scroll->setWidget(page);parameterPage=page;
        auto* form=new QFormLayout(page);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        const auto& desc=controls->api();
        QString last;
        for(uint32_t i=0;i<desc.parameter_count;++i){
            const auto& param=desc.parameters[i];
            const auto group=QString::fromUtf8(param.group);
            if(!group.isEmpty() && last!=group){
                auto* title=new QLabel(group);
                title->setTextFormat(Qt::PlainText);
                auto font=title->font();font.setBold(true);title->setFont(font);
                form->addRow(title);last=group;
            }
            auto* label=new QLabel(QString::fromUtf8(param.name));label->setTextFormat(Qt::PlainText);
            QWidget* field;
            if(param.labels){
                auto* combo=new Selector;
                combo->addItems(QString::fromUtf8(param.labels).split('|'));
                combo->setProperty("base",int(param.minimum));
                combo->setCurrentIndex(int(controls->get(param.id)-param.minimum));
                QObject::connect(combo,&QComboBox::activated,generic.data(),[this,id=param.id,base=param.minimum](int n){
                    commit(id,base+n);
                });
                field=combo;
            }else{
                auto* value=new QDoubleSpinBox;
                value->setKeyboardTracking(false);value->setDecimals((param.flags&AY_DISCRETE)?0:4);
                value->setRange(param.minimum,param.maximum);
                value->setSingleStep((param.flags&AY_DISCRETE)?1:std::max(0.0001,(param.maximum-param.minimum)/100.0));
                value->setValue(controls->get(param.id));
                QObject::connect(value,&QDoubleSpinBox::valueChanged,generic.data(),[this,id=param.id](double v){
                    if(available())commit(id,float(v));
                });
                QObject::connect(value,&QDoubleSpinBox::editingFinished,generic.data(),[this,value,id=param.id]{
                    // Refocusing a rounded copy of the loaded value is not
                    // a request to change the instrument's stored precision.
                    if(!available() && std::abs(value->value()-controls->get(id))>.5*std::pow(10.,-value->decimals()))
                        commit(id,float(value->value()));
                });
                field=value;
            }
            capture->context(field,param.id);
            label->setBuddy(field);field->setEnabled(param.minimum!=param.maximum);
            field->setObjectName("ayParam"+QString::number(param.id));
            field->setAccessibleName(label->text());
            form->addRow(label,field);widgets.insert(param.id,field);
        }
        if(!desc.parameter_count)form->addRow(new QLabel("No editable parameters"));
        auto* buttons=new QHBoxLayout;root->addLayout(buttons);
        if(!factoryFolder(code->pkg.path).isEmpty()){
            factoryButton=new QPushButton("Factory…");
            factoryButton->setObjectName("ayFactoryPreset");
            factoryButton->setToolTip("Choose a factory preset from this instrument");
            buttons->addWidget(factoryButton);
            QObject::connect(factoryButton.data(),&QPushButton::clicked,generic.data(),
                             [this]{auto lease=weak_from_this().lock();
                                 if(lease && lifetime && !closing)owner.browseFactory(track,generic.data());});
        }
        auto* load=new QPushButton("Load preset…");buttons->addWidget(load);
        auto* save=new QPushButton("Save new preset…");buttons->addWidget(save);buttons->addStretch();
        QObject::connect(load,&QPushButton::clicked,generic.data(),[this]{owner.loadPreset(track);});
        QObject::connect(save,&QPushButton::clicked,generic.data(),[this]{owner.savePreset(track);});
        loadButton=load;saveButton=save;refreshBankControls();
        generic->resize(415,std::min(550,owner.w.height()-25));
    }
    static bool onUiThread(void* context) noexcept {
        return context && static_cast<Editor*>(context)->uiThread==std::this_thread::get_id();
    }
    static int32_t read(void* context,uint32_t param,float* output) noexcept {
        if(!onUiThread(context) || !output)return 0;
        try{*output=static_cast<Editor*>(context)->controls->get(param);return 1;}catch(...){return 0;}
    }
    static int32_t edit(void* context,uint32_t stage,uint32_t id,float value) noexcept {
        if(!onUiThread(context) || !id)return 0;
        auto& self=*static_cast<Editor*>(context);
        if(self.closing || self.stateBusy || self.bankBusy || self.missingBank())return 0;
        try{
            if(stage==AY_EDIT_BEGIN){
                if(self.gesture)return 0;
                self.startValue=self.controls->get(id);
                self.armAtBegin=self.available()?self.capture->generation():0;
                self.gesture=id;return 1;
            }
            if(self.gesture!=id)return 0;
            if(stage==AY_EDIT_SET)return self.controls->set(id,value);
            if(stage!=AY_EDIT_END && stage!=AY_EDIT_CANCEL)return 0;
            self.gesture=0;
            if(stage==AY_EDIT_CANCEL)return self.controls->load(self.current);
            if(self.commit(id,value,true))return 1;
            self.controls->load(self.current);return 0;
        }catch(...){return 0;}
    }
    static int32_t preview(void* context,uint32_t id,uint32_t midi,float velocity) noexcept {
        if(!onUiThread(context) || !id || midi>127)return 0;
        auto& self=*static_cast<Editor*>(context);
        if(self.closing)return 0;
        try{return self.owner.preview(self.track,id,int(midi),velocity);}catch(...){return 0;}
    }
    static uint32_t meters(void* context,uint8_t* out,uint32_t capacity) noexcept {
        if(!onUiThread(context))return 0;
        auto& self=*static_cast<Editor*>(context);
        if(self.closing)return 0;
        return self.owner.meters(self.track,out,capacity);
    }
    bool mediaRequest(uint64_t owner,uint64_t key) const noexcept{
        return lifetime && !closing && owner==instance && key==revision;
    }
    static int32_t header(void* ctx,AyMediaHeaderV1* out) noexcept try{
        if(!onUiThread(ctx) || !out)return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(!self.lifetime || self.closing)return 0;
        *out={};out->instance=self.instance;out->revision=self.revision;
        const auto& bank=self.catalog;
        out->status=bank?AY_MEDIA_READY:self.expectedBank.empty()?AY_MEDIA_EMPTY:AY_MEDIA_MISSING;
        if(bank){out->count=uint32_t(bank->programs.size());boundedUtf8(out->label,sizeof(out->label),bank->label);}
        return 1;
    }catch(...){return 0;}
    static int32_t rows(void* ctx,uint64_t instance,uint64_t generation,uint32_t start,
                        uint32_t count,AyMediaRowV1* out) noexcept try{
        if(!onUiThread(ctx) || !out)return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(!self.mediaRequest(instance,generation) || !self.catalog || count>AY_EDITOR_MEDIA_PAGE_V1)return 0;
        const auto& entries=self.catalog->programs;
        if(start>entries.size() || count>entries.size()-start)return 0;
        for(uint32_t i=0;i<count;++i){
            const auto& row=entries[start+i];
            out[i]={row.bank,row.program,{}};
            boundedUtf8(out[i].name,sizeof(out[i].name),row.name);
        }
        return 1;
    }catch(...){return 0;}
    static int32_t choose(void* ctx,uint64_t instance,uint64_t generation,uint32_t relink) noexcept{
        if(!onUiThread(ctx) || relink>1)return -1;
        auto& self=*static_cast<Editor*>(ctx);
        if(!self.mediaRequest(instance,generation) || self.gesture)return -1;
        auto lease=self.weak_from_this().lock();
        if(!lease)return -1;
        int result=-1;
        try{
            result=self.owner.chooseBank(self.track,bool(relink),QApplication::activeWindow());
        }catch(...){}
        // Even if the nested file chooser changes the song, this callback
        // returns to the companion before its old panel can be destroyed.
        QTimer::singleShot(0,qApp,[lease=std::move(lease)]{});
        return result;
    }
    static int32_t audition(void* ctx,uint64_t instance,uint64_t generation,uint32_t bank,
                            uint32_t program,uint32_t note,float velocity) noexcept try{
        if(!onUiThread(ctx) || note>127 || !std::isfinite(velocity) || velocity<0 || velocity>1)return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(!self.mediaRequest(instance,generation) || !self.catalog ||
           !self.catalog->has(bank,program))return 0;
        constexpr uint32_t cookie=0xffffff01u;
        return self.owner.preview(self.track,cookie,int(note),velocity,IvoryProgram,int(bank*128+program));
    }catch(...){return 0;}
    // Digest-bound transfer, never an editor-provided path. The identity
    // stays local to this exact panel, not the plug-in or the track number.
    static int32_t bankHeader(void* ctx,AyBankHeaderV1* out) noexcept try{
        if(!onUiThread(ctx) || !out)return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(!self.lifetime || self.closing || !self.code->acceptsMedia() ||
           self.observedBinding.lock()!=self.owner.w.song.tracks[self.track].ay.binding)return 0;
        *out={};out->instance=self.instance;out->revision=self.bankRevision;
        if(self.catalog){
            const auto& view=self.catalog->bytes->view();
            out->status=AY_BANK_READY;out->bytes=view.bytes;
            std::memcpy(out->sha256,view.sha256,sizeof(out->sha256));
        }else if(self.missingBank()){
            auto digest=QByteArray::fromHex(QByteArray::fromStdString(self.expectedBank));
            if(digest.size()!=sizeof(out->sha256))return 0;
            out->status=AY_BANK_MISSING;
            std::memcpy(out->sha256,digest.constData(),sizeof(out->sha256));
        }
        return 1;
    }catch(...){return 0;}
    bool matches(const AyBankHeaderV1& expected) noexcept{
        AyBankHeaderV1 current{};
        return bankHeader(this,&current) && !gesture && ay_bank_matches_v1(&current,&expected);
    }
    static int32_t readBank(void* ctx,const AyBankHeaderV1* expected,uint8_t* out,uint64_t capacity) noexcept{
        if(!onUiThread(ctx) || !expected || !out || expected->status!=AY_BANK_READY ||
           !capacity || capacity!=expected->bytes || capacity>AY_MAX_MEDIA_V2)return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(self.bankBusy || self.stateBusy || !self.matches(*expected))return 0;
        std::memcpy(out,self.catalog->bytes->bytes().data(),size_t(capacity));
        return 1;
    }
    int transfer(AyBankHeaderV1 expected,bool relink,sdk::BankPtr generated){
        if(bankBusy || stateBusy || !matches(expected))return -1;
        auto lease=weak_from_this().lock();
        if(!lease)return -1;
        bankBusy=true;
        const int result=owner.chooseBank(track,relink,QApplication::activeWindow(),std::move(generated),
            [this,expected]{return matches(expected);});
        bankBusy=false;
        QTimer::singleShot(0,qApp,[lease=std::move(lease)]{});
        return result;
    }
    static int32_t chooseFile(void* ctx,const AyBankHeaderV1* expected,uint32_t relink) noexcept try{
        if(!onUiThread(ctx) || !expected || relink>1 ||
           (expected->status==AY_BANK_MISSING)!=bool(relink))return -1;
        return static_cast<Editor*>(ctx)->transfer(*expected,bool(relink),{});
    }catch(...){return -1;}
    static int32_t applyBank(void* ctx,const AyBankHeaderV1* expected,const uint8_t* data,uint64_t size) noexcept try{
        if(!onUiThread(ctx) || !expected || expected->status==AY_BANK_MISSING ||
           !data || !size || size>AY_MAX_MEDIA_V2)return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(self.bankBusy || self.stateBusy || !self.matches(*expected))return 0;
        return self.transfer(*expected,false,sdk::Bank::copy({data,size_t(size)}))==1;
    }catch(...){return 0;}
    // Native editor state is a bounded patch, never a path, executable or
    // retained DSP pointer. The exact binding and its generation both matter:
    // an Undo may restore the same shared_ptr and the same bytes (ABA).
    bool stateReady() const noexcept{
        if(!lifetime || closing || gesture || bankBusy || !instance || !bankRevision ||
           current.empty() || current.size()>AY_MAX_STATE || code->pkg.editor.isEmpty())return false;
        const auto& b=owner.w.song.tracks[track].ay.binding;
        return b && observedBinding.lock()==b && current==b->state &&
               b->bankSha==expectedBank && owner.bank(track)==catalog &&
               (catalog || b->bankSha.empty());
    }
    static uint32_t readState(void* ctx,AyStateStampV1* stamp,uint8_t* dst,uint32_t cap) noexcept try{
        if(!onUiThread(ctx) || !stamp || cap>AY_MAX_STATE || (!dst && cap))return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(self.stateBusy || !self.stateReady() || (dst && cap<self.current.size()))return 0;
        if(dst)std::memcpy(dst,self.current.data(),self.current.size());
        *stamp={self.instance,self.bankRevision};
        return uint32_t(self.current.size());
    }catch(...){return 0;}
    bool stateMatches(const AyStateStampV1* stamp,const uint8_t* bytes,uint32_t n) const noexcept{
        const AyStateStampV1 key{instance,bankRevision};
        return stateReady() && ay_state_matches_v1(&key,current.data(),uint32_t(current.size()),stamp,bytes,n);
    }
    static int32_t applyState(void* ctx,const AyStateStampV1* stamp,const uint8_t* expected,uint32_t n,
                              const uint8_t* next,uint32_t bytes) noexcept try{
        if(!onUiThread(ctx) || !ay_valid_patch_v1(next,bytes))return 0;
        auto& self=*static_cast<Editor*>(ctx);
        if(self.stateBusy || !self.stateMatches(stamp,expected,n))return 0;
        auto lease=self.weak_from_this().lock();
        // Reject writes during construction, teardown or reentrant validation.
        if(!lease || !self.handle || !self.api)return 0;
        struct Guard{
            bool& busy;
            std::shared_ptr<Editor>& panel;
            ~Guard(){
                busy=false;
                // A failed refresh can detach us. Destroy only after the
                // companion regains control, never on a callback stack.
                if(panel.use_count()==1)QTimer::singleShot(0,qApp,[hold=std::move(panel)]{});
            }
        } guard{self.stateBusy,lease};
        self.stateBusy=true;
        const auto ticket=*stamp;
        const sdk::State old(expected,expected+n),proposal(next,next+bytes);
        if(old==proposal)return 1;
        const auto binding=self.code->binding(proposal,self.expectedBank);
        sdk::Instance probe(*self.code->module,Rate);
        self.code->restore(probe,binding,self.catalog?self.catalog->bytes:sdk::BankPtr{});
        const auto canonical=probe.save();
        if(!self.stateMatches(&ticket,old.data(),n))return 0;
        if(canonical==old)return 1;
        if(self.bankRevision==UINT64_MAX)return 0;
        return self.owner.apply(self.track,canonical)?1:0;
    }catch(...){return 0;}
    void loadCompanion(){
        const auto& p=code->pkg;QDir dir(p.path);
        const auto currentPkg=inspect(p.path,p.id,p.pin);
        if(currentPkg!=p)throw std::runtime_error("Editor package changed");
        auto path=dir.filePath(p.editor);
#ifdef _WIN32
        struct Lock {
            HANDLE file;
            ~Lock(){if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);}
        } lock{CreateFileW(path.toStdWString().c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                          FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
        if(lock.file==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot lock approved editor");
#endif
        const auto bytes=verifiedFile(path,p.editorPin);
        const auto asset=p.asset.isEmpty()?QByteArray{}:verifiedFile(dir.filePath(p.asset),p.assetPin);
#ifndef _WIN32
        privateDir=std::make_unique<QTemporaryDir>();
        path=privateDir->filePath(p.editor);
        QFile stage(path);
        if(!privateDir->isValid() || !stage.open(QIODevice::NewOnly|QIODevice::WriteOnly) ||
           stage.write(bytes)!=bytes.size() || !stage.flush())throw std::runtime_error("Cannot stage approved editor");
        stage.close();
#endif
        library.setFileName(path);
        library.setLoadHints(QLibrary::ResolveAllSymbolsHint);
        if(!library.load())throw std::runtime_error("Cannot load approved editor");
        auto entry=reinterpret_cast<AyEditorEntryV1>(library.resolve("ayaori_editor_v1"));
        if(!entry)throw std::runtime_error("Editor ABI not found");
        api=entry(AY_EDITOR_ABI_V1);
        auto* telemetry=code->module->telemetry();
        if(!api || api->abi!=AY_EDITOR_ABI_V1 || api->size!=sizeof(*api) || !api->id ||
           api->id!=code->module->metadata().id || api->reserved ||
           (api->meterBytes && (!telemetry || api->meterBytes!=telemetry->bytes)) ||
           !api->create || !api->show || !api->close || !api->visible || !api->destroy)
            throw std::runtime_error("Editor ABI mismatch");
        bridge={AY_EDITOR_ABI_V1,sizeof(AyEditorHostV1),this,read,edit,preview,meters,
                asset.isEmpty()?nullptr:reinterpret_cast<const uint8_t*>(asset.constData()),uint32_t(asset.size()),0};
        if(code->acceptsMedia() && code->module->metadata().id==IvoryId){
            mediaBridge={AY_EDITOR_MEDIA_ABI_V1,sizeof(AyEditorMediaV1),this,header,rows,choose,audition};
            if(auto factory=reinterpret_cast<AyCreateMediaEditorV1>(library.resolve(AY_EDITOR_MEDIA_SYMBOL_V1)))
                handle=factory(&bridge,&mediaBridge);
        }
        if(!handle && code->acceptsMedia()){
            bankBridge={AY_EDITOR_BANK_ABI_V1,sizeof(AyEditorBankV1),this,bankHeader,readBank,chooseFile,applyBank};
            if(auto factory=reinterpret_cast<AyCreateBankEditorV1>(library.resolve(AY_EDITOR_BANK_SYMBOL_V1)))
                handle=factory(&bridge,&bankBridge);
        }
        if(!handle){
            stateBridge={AY_EDITOR_STATE_ABI_V1,sizeof(AyEditorStateV1),this,readState,applyState};
            if(auto factory=reinterpret_cast<AyCreateStateEditorV1>(library.resolve(AY_EDITOR_STATE_SYMBOL_V1)))
                handle=factory(&bridge,&stateBridge);
        }
        if(!handle)handle=api->create(&bridge);
        bridge.asset=nullptr;bridge.assetBytes=0;
        if(!handle)throw std::runtime_error("Editor creation failed");
    }
};
}
int Host::captureTarget() const{
    const bool mix=w.mode==View::Mixer && w.mixer;
    const int bus=mix?w.mixer->selectedBus():w.track;
    if(bus<0 || bus>=MaxTracks || !w.song.tracks[bus].active || !w.song.tracks[bus].ay.binding)return -1;
    // Match the top knob: an FX insert or external effect, not the instrument,
    // is the current destination in this mixer context.
    if(mix && ((w.mixer->selectedInsert() && w.song.rack.bus[bus].find(w.mixer->selectedInsert())) ||
               w.song.tracks[bus].externalFx.source.binding))return -1;
    return bus;
}
void Host::syncCaptureSource(){
    if(!captureStack)return;
    const int bus=captureTarget();
    auto* strip=captureStack->parentWidget();
    for(int i=0;bus>=0 && i<captureStack->count();++i){
        auto* page=captureStack->widget(i);
        if(page->property("ayTrack").toInt()!=bus)continue;
        captureStack->setCurrentIndex(i);
        const auto channel=w.trackTitle(bus);
        const auto name=page->property("ayPluginName").toString();
        const auto caption=QString("%1 · %2").arg(bus+1).arg(channel==name?name:channel+" · "+name);
        auto* label=strip->findChild<QLabel*>("ayCaptureSource",Qt::FindDirectChildrenOnly);
        if(label->text()!=caption){label->setText(caption);label->setToolTip(caption);}
        strip->show();return;
    }
    // A companion may remain open on another track. It cannot be the
    // selected channel's source; hiding its controls also cancels its arm.
    strip->hide();
}
std::shared_ptr<Panel> createPanel(Host& h,int track,Code code,const AyBinding& binding){
    return std::make_shared<Editor>(h,track,std::move(code),binding);
}
} // namespace ui::native
