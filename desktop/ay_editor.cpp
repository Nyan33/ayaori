// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "ay_host.hpp"
#include "window.hpp"
#include "capture_bar.hpp"
#include <cmath>
#include <QScreen>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLibrary>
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
struct Editor final:Panel {
    Host& owner;
    int track;
    Code code;
    sdk::Instance controls;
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
    std::unique_ptr<QDialog> generic;
    QMap<uint32_t,QWidget*> widgets;
#ifndef _WIN32
    std::unique_ptr<QTemporaryDir> privateDir;
#endif
    QLibrary library;
    const AyEditorV1* api=nullptr;
    void* handle=nullptr;
    AyEditorHostV1 bridge{};

    Editor(Host& h,int t,Code c,const AyBinding& b)
        :owner(h),track(t),code(std::move(c)),controls(*code->module,Rate){
        sync(b);
        if(!code->pkg.editor.isEmpty()){
            try{loadCompanion();companionHeader();return;}
            catch(const std::exception&){
                if(handle){api->close(handle);api->destroy(handle);handle=nullptr;}
                generic.reset();capture=nullptr;companionWatch=nullptr;
                owner.w.status->setText("Editor unavailable. Showing instrument parameters.");
            }
        }
        fallback();
    }
    ~Editor() override{
        // A focused line edit may emit editingFinished while its parent
        // is torn down. It must not write into a replacement track.
        closing=true;
        for(auto* field:widgets)field->blockSignals(true);
        generic.reset();
        if(handle){api->close(handle);api->destroy(handle);}
        owner.endPreview(track);
    }
    void sync(const AyBinding& b) override{
        if(current==b.state)return;
        if(!controls.load(b.state))throw std::runtime_error("Instrument rejected saved parameters");
        current=b.state;gesture=0;restoreFields();
    }
    void restoreFields(){
        for(auto it=widgets.begin();it!=widgets.end();++it){
            QSignalBlocker noEvents(it.value());
            const auto v=controls.get(it.key());
            if(auto* spin=qobject_cast<QDoubleSpinBox*>(it.value()))spin->setValue(v);
            else if(auto* combo=qobject_cast<QComboBox*>(it.value()))
                combo->setCurrentIndex(int(v)-combo->property("base").toInt());
        }
    }
    void present() override{
        if(handle){
            // ABI 2.1 owns its own native window. Keep host controls in a
            // labelled tool window rather than modifying the plug-in surface.
            // Some window systems ignore WA_ShowWithoutActivating. Show
            // the host tools first so the editor still gets keyboard focus.
            if(generic){
                generic->setAttribute(Qt::WA_ShowWithoutActivating);
                generic->show();companionWatch->start();
            }
            if(!api->show(handle)){
                if(generic){generic->hide();companionWatch->stop();}
                throw std::runtime_error("Editor could not be opened");
            }
            return;
        }
        generic->showNormal();generic->raise();generic->activateWindow();
    }
    bool available() const{
        return !closing && capture && capture->armed() && (!handle || api->visible(handle));
    }
    std::optional<ControlInfo> info(uint32_t id,float value) const{
        const auto& binding=owner.w.song.tracks[track].ay.binding;
        const auto& api=controls.api();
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
            if(closing || ticket!=capture->generation() || !capture->isVisible() || (handle && !api->visible(handle)) ||
               !source || source!=owner.w.song.tracks[track].ay.binding)return;
            const auto key=ControlKey::make(track,DeviceKind::AyInstrument,id);
            const auto target=controlTarget(key,control.steps>0);
            if(!touched && owner.w.song.find(target))owner.w.placeAutomation(target);
            else owner.w.captureParameter(key,control);
        });
    }
    void setupCapture(QVBoxLayout* box){
        capture=new CaptureBar(generic.get(),owner.w.prefs.touch);
        box->addWidget(capture);
        const auto& api=controls.api();
        for(uint32_t i=0;i<api.parameter_count;++i){
            const auto& p=api.parameters[i];
            if(!info(p.id,controls.get(p.id)))continue;
            const auto group=QString::fromUtf8(p.group);
            auto text=group.isEmpty()?QString():group+"  ·  ";
            text+=QString::fromUtf8(p.name);
            capture->add(p.id,text,[this,id=p.id]{
                if(auto entry=info(id,controls.get(id)))submit(id,*entry);
            });
        }
        capture->seal();
    }
    void companionHeader(){
        generic=std::make_unique<QDialog>(&owner.w,Qt::Tool|Qt::WindowTitleHint|Qt::WindowCloseButtonHint);
        generic->setObjectName("ayAutomation");
        generic->setProperty("ayTrack",track);
        generic->setWindowTitle(QString("%1 · %2 · %3").arg(track+1).arg(owner.w.trackTitle(track),code->pkg.name));
        auto* layout=new QVBoxLayout(generic.get());setupCapture(layout);
        generic->setFixedSize(300,generic->sizeHint().height());
        const QRect available=owner.w.screen()->availableGeometry();
        const int offset=track%6;
        const auto point=owner.w.mapToGlobal(QPoint(15+track/6*305,80+offset*(generic->height()+38)));
        generic->move(std::clamp(point.x(),available.left(),std::max(available.left(),available.right()-300)),
                      std::clamp(point.y(),available.top()+30,std::max(available.top()+30,available.bottom()-generic->height())));
        companionWatch=new QTimer(generic.get());companionWatch->setInterval(120);
        QObject::connect(companionWatch,&QTimer::timeout,generic.get(),[this]{
            if(!api->visible(handle) || !generic->isVisible()){
                capture->cancel();generic->hide();companionWatch->stop();
            }
        });
    }
    bool commit(uint32_t param,float value,bool fromEditor=false){
        if(closing)return false;
        // Escape, editor closure or arming a different instance while the
        // knob is still down must not turn a cancelled capture into a write.
        if(fromEditor && armAtBegin && (!available() || armAtBegin!=capture->generation()))
            return controls.load(current);
        const auto old=fromEditor?startValue:controls.get(param);
        if(!controls.set(param,value))return false;
        if(available() && (!fromEditor || armAtBegin==capture->generation()) && old!=controls.get(param)){
            if(auto control=info(param,controls.get(param))){
                // Capture must be a single undoable edit, and not change
                // the preset heard before the beginning of the new clip.
                if(!controls.load(current))return false;
                restoreFields();submit(param,*control,true);return true;
            }
            capture->unsupported();
        }
        auto previous=current;
        current=controls.save();
        if(owner.apply(track,current))return true;
        current=std::move(previous);controls.load(current);return false;
    }
    void fallback(){
        generic=std::make_unique<QDialog>(&owner.w,Qt::Window|Qt::WindowTitleHint|Qt::WindowSystemMenuHint|
            Qt::WindowCloseButtonHint|Qt::WindowMaximizeButtonHint|Qt::WindowMinimizeButtonHint);
        generic->setObjectName("ayParameters");
        generic->setWindowTitle(code->pkg.name+" · "+owner.w.trackTitle(track));
        auto* root=new QVBoxLayout(generic.get());setupCapture(root);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);root->addWidget(scroll);
        auto* page=new QWidget;scroll->setWidget(page);
        auto* form=new QFormLayout(page);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        const auto& desc=controls.api();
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
                combo->setCurrentIndex(int(controls.get(param.id)-param.minimum));
                QObject::connect(combo,&QComboBox::activated,generic.get(),[this,id=param.id,base=param.minimum](int n){
                    commit(id,base+n);
                });
                field=combo;
            }else{
                auto* value=new QDoubleSpinBox;
                value->setKeyboardTracking(false);value->setDecimals((param.flags&AY_DISCRETE)?0:4);
                value->setRange(param.minimum,param.maximum);
                value->setSingleStep((param.flags&AY_DISCRETE)?1:std::max(0.0001,(param.maximum-param.minimum)/100.0));
                value->setValue(controls.get(param.id));
                QObject::connect(value,&QDoubleSpinBox::valueChanged,generic.get(),[this,id=param.id](double v){
                    if(available())commit(id,float(v));
                });
                QObject::connect(value,&QDoubleSpinBox::editingFinished,generic.get(),[this,value,id=param.id]{
                    // Refocusing a rounded copy of the loaded value is not
                    // a request to change the instrument's stored precision.
                    if(!available() && std::abs(value->value()-controls.get(id))>.5*std::pow(10.,-value->decimals()))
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
        auto* load=new QPushButton("Load preset…");buttons->addWidget(load);
        auto* save=new QPushButton("Save new preset…");buttons->addWidget(save);buttons->addStretch();
        QObject::connect(load,&QPushButton::clicked,generic.get(),[this]{owner.loadPreset(track);});
        QObject::connect(save,&QPushButton::clicked,generic.get(),[this]{owner.savePreset(track);});
        generic->resize(415,std::min(550,owner.w.height()-25));
    }
    static bool onUiThread(void* context) noexcept {
        return context && static_cast<Editor*>(context)->uiThread==std::this_thread::get_id();
    }
    static int32_t read(void* context,uint32_t param,float* output) noexcept {
        if(!onUiThread(context) || !output)return 0;
        try{*output=static_cast<Editor*>(context)->controls.get(param);return 1;}catch(...){return 0;}
    }
    static int32_t edit(void* context,uint32_t stage,uint32_t id,float value) noexcept {
        if(!onUiThread(context) || !id)return 0;
        auto& self=*static_cast<Editor*>(context);
        if(self.closing)return 0;
        try{
            if(stage==AY_EDIT_BEGIN){
                if(self.gesture)return 0;
                self.startValue=self.controls.get(id);
                self.armAtBegin=self.available()?self.capture->generation():0;
                self.gesture=id;return 1;
            }
            if(self.gesture!=id)return 0;
            if(stage==AY_EDIT_SET)return self.controls.set(id,value);
            if(stage!=AY_EDIT_END && stage!=AY_EDIT_CANCEL)return 0;
            self.gesture=0;
            if(stage==AY_EDIT_CANCEL)return self.controls.load(self.current);
            if(self.commit(id,value,true))return 1;
            self.controls.load(self.current);return 0;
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
        const auto asset=verifiedFile(dir.filePath(p.asset),p.assetPin);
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
                reinterpret_cast<const uint8_t*>(asset.constData()),uint32_t(asset.size()),0};
        handle=api->create(&bridge);
        bridge.asset=nullptr;bridge.assetBytes=0;
        if(!handle)throw std::runtime_error("Editor creation failed");
    }
};
}
std::unique_ptr<Panel> createPanel(Host& h,int track,Code code,const AyBinding& binding){
    return std::make_unique<Editor>(h,track,std::move(code),binding);
}
} // namespace ui::native
