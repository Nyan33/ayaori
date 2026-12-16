// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "../project_assets.hpp"
#include "control_lane.hpp"
#include <QDoubleSpinBox>
#include <QLineEdit>
#include "window.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QPushButton>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
bool tablePaused(const Song& song,Target t){
    if(t.owner<1||t.owner>int(song.tracks.size())||(t.param!=Param::MorphA&&t.param!=Param::MorphB))return false;
    const auto& patch=song.rack.instruments[t.owner-1].kinu;
    return patch&&patch->osc[t.param==Param::MorphB?1:0].sample;
}
QString title(const Window& w,Target t){
    if(bound(t))return boundCaption(w.song,t);
    if(isKinu(t.param))return QString::fromWCharArray(describe(t)->name);
    return t==Tempo?"Tempo":w.trackTitle(t.owner-1)+(t.param==Param::Gain?" · Gain":" · Mute");
}
QColor color(Target t){
    if(t.key.orphan)return low;
    const int bus=bound(t)?t.key.bus():t.owner-1;
    return bus<0 || bus>=MaxTracks ? amber : trackColor[bus%(std::size(trackColor)-1)];
}
class NativeValue final:public QDoubleSpinBox{
    QString textFromValue(double input)const override{
        // Full stored precision without displaying e.g. 25.000000000.
        return locale().toString(input,'g',11);
    }
};
QString valueText(Target t,int value){
    if(t==Tempo)return QString::number(value)+" BPM";
    if(t.param==Param::Cutoff)return QString::number(value)+" Hz";
    if(t.param==Param::Mute)return value?"Muted":"Audible";
    return QString::number(value)+"%";
}
}
void Window::automationMenu(QWidget* widget,Target target){
    widget->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(widget,&QWidget::customContextMenuRequested,this,[this,target,widget](QPoint p){
        showAutomationMenu(widget->mapToGlobal(p),target);
    });
}
void Window::controlMenu(QWidget* widget,ControlKey key){
    widget->setContextMenuPolicy(Qt::CustomContextMenu);
    if(auto* field=qobject_cast<QAbstractSpinBox*>(widget))
        if(auto* text=field->findChild<QLineEdit*>())text->setContextMenuPolicy(Qt::NoContextMenu);
    connect(widget,&QWidget::customContextMenuRequested,this,[this,key,widget](QPoint p){
        if(auto info=song.control(key))
            showAutomationMenu(widget->mapToGlobal(p),controlTarget(key,info->steps>0));
    });
}
void Window::showAutomationMenu(QPoint global,Target target,std::function<void()> exact){
    QMenu menu;
    menu.setObjectName("parameterMenu");
    if(!target.key.orphan)
        menu.addAction("Create automation clip",this,[this,target]{placeAutomation(target);});
    if(auto* existing=song.find(target)){
        int id=existing->id;
        if(auto* selected=song.clipById(arrange->selectedId);selected && selected->target==target)id=selected->id;
        menu.addAction("Show automation",this,[this,id]{changeView(View::Arrange);arrange->reveal(track,id);});
        menu.addAction("Edit automation clip…",this,[this,id]{editAutomation(id);});
        menu.addAction("Remove automation clip",this,[this,id]{removeAutomation(id);});
    }
    bool type=false;
    if(exact){
        menu.addSeparator();
        menu.addAction("Type value…",&menu,[&]{type=true;});
    }
    if(!menu.isEmpty())menu.exec(global);
    // Opening the spin editor while a menu still owns the keyboard
    // sends it editingFinished immediately on close.
    if(type)exact();
}
int Window::captureParameter(ControlKey key,const ControlInfo& info){
    return placeAutomation(controlTarget(key,info.steps>0),-1,-1,-1,&info);
}
int Window::placeAutomation(Target t,int lane,int first,int end,const ControlInfo* supplied){
    if(!describe(t) || t.key.orphan || (t.owner && !song.tracks[t.owner-1].active))return 0;
    if(tablePaused(song,t)){
        status->setText("Switch the oscillator to Wavetable to automate Morph.");return 0;
    }
    if(lane<0){
        if(bound(t))lane=t.key.kind==OwnerKind::Track?t.key.bus():-1;
        else lane=t.owner?t.owner-1:song.tracks[track].active?track:-1;
    }
    if(first<0){
        if(song.cycle!=Cycle{} || sound.looping()){
            const auto region=song.loopRange();
            first=region.first;
            end=region.end;
        }else{
            // Explicit ruler selections win even when looping is off.
            // Otherwise start at the playhead, not the downbeat. Round
            // forward to the edit grid unless on the very last step.
            const int pos=std::clamp(tick(),0,song.endTick()-1);
            first=std::min(song.endTick()-Step,(pos+Step-1)/Step*Step);
            end=std::min(song.endTick(),first+song.meter.at(first).barTicks());
            for(auto& marker:song.meter.points)
                if(marker.tick>first){end=std::min(end,marker.tick);break;}
            for(const auto& clip:song.automation)
                if(clip.target==t && clip.first>first)end=std::min(end,clip.first);
        }
    }else if(end<0){
        end=std::min(MaxSongTicks,first+song.meter.at(first).barTicks());
        for(const auto& clip:song.automation)
            if(clip.target==t && clip.first>first)end=std::min(end,clip.first);
    }
    if(!Cycle{first,end}.valid())return 0;
    for(const auto& existing:song.automation)
        if(existing.target==t && existing.first<end && first<existing.end){
            const int id=existing.id;
            changeView(View::Arrange);arrange->reveal(track,id);
            status->setText("This parameter already has automation here. Choose an empty range on the ruler.");
            return 0;
        }
    const auto before=song;
    const auto id=supplied?song.placeControl(t.key,*supplied,first,end,lane,ControlSeed::Touched):song.place(t,first,end,lane);
    if(!id){
        status->setText("Automation not added. Check the target, available space and clip limit.");
        return 0;
    }
    if(!commit(before))return 0;
    changeView(View::Arrange);
    arrange->reveal(track,id);
    return id;
}
void Window::automation(Target t){
    if(auto* a=song.find(t)){
        const auto id=a->id;
        changeView(View::Arrange);arrange->reveal(track,id);
    }else placeAutomation(t);
}
void Window::removeAutomation(int id){
    if(!song.clipById(id))return;
    edit([&]{if(!assets::detachAutomation(song,id))status->setText("Project is full. Remove unused automation in Project first.");});
}
void Window::editAutomation(int id,int point){
    auto* original=song.clipById(id);
    if(!original)return;
    const auto snapshot=*original;
    auto a=snapshot;
    auto t=a.target;
    auto* def=describe(t);
    QDialog d(this);d.setWindowTitle("Automation • "+title(*this,t));d.setMinimumWidth(580);
    auto v=column(&d,16,10);
    label(v,title(*this,t),color(t),16,true);
    auto list=new QListWidget;list->setObjectName("points");list->setMinimumHeight(155);v->addWidget(list,1);
    auto h=row(bar(v,38),0,8);
    auto positionField=[&](QString id,int lo,int hi){
        auto spin=new QSpinBox;spin->setObjectName(id);spin->setAccessibleName(id);
        spin->setRange(lo,hi);spin->setAlignment(Qt::AlignCenter);
        spin->setMinimumWidth(68);h->addWidget(spin);return spin;
    };
    auto barNumber=positionField("bar",1,MaxSongTicks/Step+1);label(h,":",dim);
    auto beat=positionField("beat",1,32);label(h,":",dim);
    auto ticks=positionField("tick",0,4*PPQ-1);gap(h,2);
    QSpinBox* value=nullptr;
    NativeValue* native=nullptr;
    if(bound(t)){
        native=new NativeValue;
        native->setDecimals(12);native->setRange(a.info.minimum,a.info.maximum);
        native->setSingleStep((a.info.maximum-a.info.minimum)/(a.info.steps?a.info.steps:100));
        if(!a.info.unit.empty())native->setSuffix(" "+QString::fromStdString(a.info.unit));
        native->setObjectName("parameterValue");native->setAccessibleName(title(*this,t));
        h->addWidget(native,1);
    }else{
        value=new QSpinBox;value->setRange(def->min,def->max);value->setObjectName("value");h->addWidget(value,1);
        value->setSuffix(t==Tempo?" BPM":def->stepped?"":t.param==Param::Cutoff?" Hz":" %");value->setAccessibleName(title(*this,t));
    }
    auto mode=new Selector;mode->addItems({"Linear","Hold"});mode->setEnabled(!def->stepped);
    mode->setAccessibleName("Curve to next point");mode->setObjectName("curve");h->addWidget(mode);
    auto actions=row(bar(v,34),0,7);
    auto add=new QPushButton("Add point"),update=new QPushButton("Update"),remove=new QPushButton("Remove");
    add->setObjectName("add");update->setObjectName("update");
    actions->addWidget(add);actions->addWidget(update);actions->addWidget(remove);actions->addStretch(1);
    auto hint=label(v,"Bar : beat : tick    •    Value    •    Curve to the next point",dim);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);v->addWidget(buttons);
    int index=0;
    bool filling=false,dirty=false;
    auto fill=[&](int i){
        filling=true;
        index=i;
        auto& k=a.keys[i];auto p=song.meter.position(k.tick);
        barNumber->setValue(p.bar);beat->setValue(p.beat);ticks->setValue(p.part);
        if(native)native->setValue(a.info.native(k.value));
        else value->setValue(k.value);
        mode->setCurrentIndex(int(k.hold));
        remove->setEnabled(i!=0 && i+1<int(a.keys.size()));
        list->setCurrentRow(i);
        filling=false;dirty=false;
    };
    auto rebuild=[&](int i){
        QSignalBlocker block(list);list->clear();
        for(auto& k:a.keys){
            auto pos=song.meter.position(k.tick);
            list->addItem(QString("%1:%2:%3      ·      %4      ·      %5")
            .arg(pos.bar).arg(pos.beat).arg(pos.part,3,10,QChar('0'))
            .arg(native?boundValue(a.info,k.value):valueText(t,k.value)).arg(k.tick==a.end?"End":k.hold?"Hold":"Linear"));
        }
        fill(i);
    };
    auto put=[&](bool insert) {
        auto copy=a;
        if(!insert)copy.keys.erase(copy.keys.begin()+index);
        int time=song.meter.tick({barNumber->value(),beat->value(),ticks->value()});
        if(time<a.first || time>a.end){hint->setText("Choose a position inside this clip.");return false;}
        auto it=std::lower_bound(copy.keys.begin(),copy.keys.end(),time,
            [](auto& k,int v){return k.tick<v;});
        int i=int(it-copy.keys.begin());
        const int next=native?a.info.encode(native->value()):value->value();
        copy.keys.insert(it,{time,next,def->stepped||bool(mode->currentIndex())});
        if(!copy.valid() || !song.accepts(copy)){
            hint->setText("Keep both ends, unique positions and at most 256 points.");return false;
        }
        a=std::move(copy);rebuild(i);hint->setText("Press OK to apply the entire clip.");return true;
    };
    auto mark=[&]{if(!filling)dirty=true;};
    connect(barNumber,&QSpinBox::valueChanged,&d,mark);connect(beat,&QSpinBox::valueChanged,&d,mark);
    connect(ticks,&QSpinBox::valueChanged,&d,mark);
    if(native)connect(native,&QDoubleSpinBox::valueChanged,&d,mark);
    else connect(value,&QSpinBox::valueChanged,&d,mark);
    connect(mode,&QComboBox::currentIndexChanged,&d,mark);
    connect(list,&QListWidget::currentRowChanged,&d,[&](int i){
        if(filling||i<0)return;
        if(dirty){QSignalBlocker b(list);list->setCurrentRow(index);hint->setText("Add or update the point first.");}
        else fill(i);
    });
    connect(add,&QPushButton::clicked,&d,[&]{put(true);});
    connect(update,&QPushButton::clicked,&d,[&]{put(false);});
    connect(remove,&QPushButton::clicked,&d,[&]{a.keys.erase(a.keys.begin()+index);rebuild(index-1);});
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,&d,[&]{if(!dirty||put(false))d.accept();});
    rebuild(std::clamp(point,0,int(a.keys.size())-1));
    if(d.exec()!=QDialog::Accepted)return;
    // A worker can finish while this dialog runs. Never replace the entire
    // project with a stale snapshot just to change one curve.
    auto current=std::find_if(song.automation.begin(),song.automation.end(),
                              [&](const auto& clip){return clip.id==id;});
    if(current==song.automation.end() || *current!=snapshot)return;
    if(a!=snapshot)edit([&]{*current=std::move(a);});
    changeView(View::Arrange);arrange->reveal(track,id);
}
}
