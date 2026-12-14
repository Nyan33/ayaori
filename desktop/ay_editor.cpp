// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "ay_host.hpp"
#include "window.hpp"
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
    uint32_t gesture=0;
    bool closing=false;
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
            try{loadCompanion();return;}
            catch(const std::exception&){owner.w.status->setText("Editor unavailable. Showing instrument parameters.");}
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
        current=b.state;gesture=0;
        for(auto it=widgets.begin();it!=widgets.end();++it){
            QSignalBlocker noEvents(it.value());
            const auto v=controls.get(it.key());
            if(auto* spin=qobject_cast<QDoubleSpinBox*>(it.value()))spin->setValue(v);
            else if(auto* combo=qobject_cast<QComboBox*>(it.value()))
                combo->setCurrentIndex(int(v)-combo->property("base").toInt());
        }
    }
    void present() override{
        if(handle){if(!api->show(handle))throw std::runtime_error("Editor could not be opened");return;}
        generic->showNormal();generic->raise();generic->activateWindow();
    }
    bool commit(uint32_t param,float value){
        if(closing || !controls.set(param,value))return false;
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
        auto* root=new QVBoxLayout(generic.get());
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
                QObject::connect(value,&QDoubleSpinBox::editingFinished,generic.get(),[this,value,id=param.id]{
                    commit(id,float(value->value()));
                });
                field=value;
            }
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
    static int32_t read(void* context,uint32_t param,float* output) noexcept {
        if(!context || !output)return 0;
        try{*output=static_cast<Editor*>(context)->controls.get(param);return 1;}catch(...){return 0;}
    }
    static int32_t edit(void* context,uint32_t stage,uint32_t id,float value) noexcept {
        if(!context || !id)return 0;
        auto& self=*static_cast<Editor*>(context);
        if(self.closing)return 0;
        try{
            if(stage==AY_EDIT_BEGIN){
                if(self.gesture)return 0;
                (void)self.controls.get(id);self.gesture=id;return 1;
            }
            if(self.gesture!=id)return 0;
            if(stage==AY_EDIT_SET)return self.controls.set(id,value);
            if(stage!=AY_EDIT_END && stage!=AY_EDIT_CANCEL)return 0;
            self.gesture=0;
            if(stage==AY_EDIT_CANCEL)return self.controls.load(self.current);
            if(self.commit(id,value))return 1;
            self.controls.load(self.current);return 0;
        }catch(...){return 0;}
    }
    static int32_t preview(void* context,uint32_t id,uint32_t midi,float velocity) noexcept {
        if(!context || !id || midi>127)return 0;
        auto& self=*static_cast<Editor*>(context);
        if(self.closing)return 0;
        try{return self.owner.preview(self.track,id,int(midi),velocity);}catch(...){return 0;}
    }
    static uint32_t meters(void* context,uint8_t* out,uint32_t capacity) noexcept {
        if(!context)return 0;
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
