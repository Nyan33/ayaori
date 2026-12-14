// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "kinu_matrix.hpp"
#include <QComboBox>
#include <QGridLayout>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>

namespace ui {
namespace hardware=ayaori::devices::ui;

KinuMatrix::KinuMatrix(Patch& model,hardware::Edits callbacks):patch(model),edits(std::move(callbacks)){
    setObjectName("kinuMatrix");
    auto body=row(this,0,6);
    auto panel=new QWidget;panel->setObjectName("macroBank");panel->setAttribute(Qt::WA_StyledBackground);
    panel->setStyleSheet("#macroBank{background:#24282e;border-top:1px solid #41454d;}");
    auto left=column(panel,8,2);
    auto caption=new QHBoxLayout;left->addLayout(caption);
    label(caption,"Macros",amber,14,true);
    auto bank=new QGridLayout;left->addLayout(bank,1);
    bank->setSpacing(6);
    for(int i=0;i<ayaori::devices::KinuMacros;++i){
        auto name=QString("Macro %1").arg(i+1);
        auto* dial=dials[i]=new hardware::Dial(patch.macro[i],{name,0,100,0,1," %"},edits);
        dial->setObjectName("kinuMacro"+QString::number(i+1));
        bank->addWidget(dial,i/2,i%2);
    }
    body->addWidget(panel,26);
    auto right=new QWidget;auto list=column(right,0,3);body->addWidget(right,74);
    auto title=new QHBoxLayout;list->addLayout(title);
    label(title,"Routing",ink,14,true);title->addStretch();
    label(title,"Source   →   Destination      ·      Depth",dim,12);
    for(int i=0;i<ayaori::devices::KinuRoutes;++i)makeSlot(list,i);
    refresh();
}
void KinuMatrix::change(int i,const std::function<void(Route&)>& fn){
    if(dragging!=-1)return;
    auto& r=patch.routes[i];auto next=r;fn(next);
    if(!next.valid()||next==r){refresh();return;}
    edits.begin();r=next;edits.commit();
}
void KinuMatrix::makeSlot(QBoxLayout* list,int i){
    auto* stripe=new QWidget;
    stripe->setObjectName("matrixStrip");stripe->setAttribute(Qt::WA_StyledBackground);
    stripe->setStyleSheet("#matrixStrip{background:#24282e;border-top:1px solid #343943;}");
    auto bar=row(stripe,4,5);list->addWidget(stripe,1);
    auto& ui=rows[i];const auto key="kinuRoute"+QString::number(i+1);
    ui.power=button(bar,G::Sound,"Enable or bypass routing "+QString::number(i+1),[this,i]{
        change(i,[](Route& r){r.enabled=!r.enabled;});
    },30);ui.power->setObjectName(key+"Power");ui.power->setCheckable(true);
    auto combo=[&](QString label,const QStringList& items,int weight){
        auto* box=new Selector;box->setObjectName(key+label);box->setAccessibleName(label+" "+QString::number(i+1));
        box->addItems(items);box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        box->setMinimumWidth(94);bar->addWidget(box,weight);return box;
    };
    ui.source=combo("Source",{"None","Macro 1","Macro 2","Macro 3","Macro 4","LFO","Amplitude","Velocity","Key"},3);
    label(bar,"→",dim,15);
    ui.target=combo("Target",{"Cutoff","Blend","Morph A","Morph B","Start A","Start B","Level A","Level B","Pan A","Pan B"},3);
    ui.target->setToolTip("Start is read at note-on. LFO and amplitude can move continuous parameters.");
    auto* amount=ui.amount=new QSlider(Qt::Horizontal);
    amount->setObjectName(key+"Amount");amount->setRange(-100,100);amount->setPageStep(5);
    amount->setAccessibleName("Routing "+QString::number(i+1)+" depth");
    amount->setStyleSheet("QSlider::groove:horizontal{background:#12161a;height:6px;border-radius:3px;}"
                          "QSlider::handle:horizontal{background:#ffb85a;width:13px;border-radius:2px;margin:-6px 0;}"
                          "QSlider::handle:horizontal:disabled{background:#545c66;}");
    bar->addWidget(amount,4);
    ui.number=new QSpinBox;
    ui.number->setObjectName(key+"Number");ui.number->setAccessibleName("Depth "+QString::number(i+1));
    ui.number->setRange(-100,100);ui.number->setKeyboardTracking(false);ui.number->setSuffix(" %");
    ui.number->setFixedWidth(82);bar->addWidget(ui.number);
    ui.clear=button(bar,G::Clear,"Clear routing "+QString::number(i+1),[this,i]{
        change(i,[](Route& r){r={};});
    },28);ui.clear->setObjectName(key+"Clear");
    connect(ui.source,&QComboBox::currentIndexChanged,this,[this,i](int value){
        change(i,[value](Route& r){
            if(!value){r={};return;}
            r.from=value;if(!Route::allowed(value,r.to))r.to=Route::Cutoff;
        });
    });
    connect(ui.target,&QComboBox::currentIndexChanged,this,[this,i](int v){change(i,[v](Route& r){r.to=v;});});
    connect(ui.number,&QSpinBox::valueChanged,this,[this,i](int v){change(i,[v](Route& r){r.amount=v;});});
    connect(amount,&QSlider::sliderPressed,this,[this,i]{dragging=i;edits.begin();});
    connect(amount,&QSlider::valueChanged,this,[this,i](int v){
        if(dragging==i){patch.routes[i].amount=v;edits.paint();}
        else change(i,[v](Route& r){r.amount=v;});
    });
    connect(amount,&QSlider::sliderReleased,this,[this,i]{
        if(dragging==i){dragging=-1;edits.commit();}
    });
}
bool KinuMatrix::cancelGesture(){
    for(auto* dial:dials)if(dial->cancelGesture())return true;
    if(dragging==-1)return false;
    auto i=dragging;dragging=-1;
    rows[i].amount->setSliderDown(false);edits.cancel();return true;
}
void KinuMatrix::refresh(){
    for(auto* dial:dials)dial->update();
    for(int i=0;i<ayaori::devices::KinuRoutes;++i){
        const auto& r=patch.routes[i];auto& row=rows[i];
        const QSignalBlocker src(row.source),dst(row.target),slide(row.amount),number(row.number);
        row.source->setCurrentIndex(r.from);row.target->setCurrentIndex(r.to);
        if(auto* model=qobject_cast<QStandardItemModel*>(row.target->model())){
            for(int t=0;t<model->rowCount();++t){
                const bool table=t==Route::MorphA||t==Route::MorphB;
                const bool sample=Route::onset(t);
                const bool visible=table?!patch.osc[t-Route::MorphA].sample:sample?patch.osc[t-Route::StartA].sample:true;
                auto* item=model->item(t);
                item->setEnabled(Route::allowed(r.from,t)&&visible);
                item->setToolTip(visible?QString():table?"Switch to Wavetable":"Load a sample first");
            }
        }
        const bool present=r.from!=Route::None;
        row.power->setChecked(present&&r.enabled);row.power->setEnabled(present);
        row.clear->setEnabled(present);row.target->setEnabled(present);
        row.amount->setValue(r.amount);row.number->setValue(r.amount);
        row.amount->setEnabled(present&&r.enabled);row.number->setEnabled(present&&r.enabled);
    }
}
} // namespace ui
