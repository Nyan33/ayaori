// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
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
    if(isKinu(t.param))return QString::fromWCharArray(describe(t)->name);
    return t==Tempo?"Tempo":w.trackTitle(t.owner-1)+(t.param==Param::Gain?" · Gain":" · Mute");
}
QColor color(Target t){return t==Tempo?amber:trackColor[(t.owner-1)%(std::size(trackColor)-1)];}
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
        QMenu menu;
        menu.addAction("Create automation clip",this,[this,target]{placeAutomation(target);});
        if(auto* existing=song.find(target)){
            int id=existing->id;
            if(auto* selected=song.clipById(arrange->selectedId);selected && selected->target==target)id=selected->id;
            menu.addAction("Show automation",this,[this,id]{changeView(View::Arrange);arrange->reveal(track,id);});
            menu.addAction("Edit automation clip…",this,[this,id]{editAutomation(id);});
            menu.addAction("Remove automation clip",this,[this,id]{removeAutomation(id);});
        }
        menu.exec(widget->mapToGlobal(p));
    });
}
int Window::placeAutomation(Target t,int lane,int first,int end){
    if(!describe(t) || (t.owner && !song.tracks[t.owner-1].active))return 0;
    if(tablePaused(song,t)){
        status->setText("Switch the oscillator to Wavetable to automate Morph.");return 0;
    }
    if(lane<0)lane=t.owner?t.owner-1:song.tracks[track].active?track:-1;
    if(first<0){
        const auto region=song.loopRange();
        first=region.first;
        end=region.end;
    }else if(end<0){
        end=std::min(MaxSongTicks,first+song.meter.at(first).barTicks());
        for(const auto& clip:song.automation)
            if(clip.target==t && clip.first>first)end=std::min(end,clip.first);
    }
    if(!Cycle{first,end}.valid())return 0;
    const auto before=song;
    const auto id=song.place(t,first,end,lane);
    if(!id){
        status->setText("Automation overlaps this parameter. Select an empty range on the ruler.");
        if(auto* clip=song.find(t)){
            changeView(View::Arrange);arrange->reveal(track,clip->id);
        }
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
    edit([&]{std::erase_if(song.automation,[&](const auto& clip){return clip.id==id;});});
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
    auto value=new QSpinBox;value->setRange(def->min,def->max);value->setObjectName("value");h->addWidget(value,1);
    value->setSuffix(t==Tempo?" BPM":def->stepped?"":t.param==Param::Cutoff?" Hz":" %");value->setAccessibleName(title(*this,t));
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
        value->setValue(k.value);mode->setCurrentIndex(int(k.hold));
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
            .arg(valueText(t,k.value)).arg(k.tick==a.end?"End":k.hold?"Hold":"Linear"));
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
        copy.keys.insert(it,{time,value->value(),def->stepped||bool(mode->currentIndex())});
        if(!copy.valid() || !song.accepts(copy)){
            hint->setText("Keep both ends, unique positions and at most 256 points.");return false;
        }
        a=std::move(copy);rebuild(i);hint->setText("Press OK to apply the entire clip.");return true;
    };
    auto mark=[&]{if(!filling)dirty=true;};
    connect(barNumber,&QSpinBox::valueChanged,&d,mark);connect(beat,&QSpinBox::valueChanged,&d,mark);
    connect(ticks,&QSpinBox::valueChanged,&d,mark);connect(value,&QSpinBox::valueChanged,&d,mark);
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
