// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
constexpr int head=32,left=188;
constexpr Target targets[]={Tempo,{Param::Gain,1},{Param::Mute,1},{Param::Gain,2},{Param::Mute,2},
                            {Param::Gain,3},{Param::Mute,3}};
QString title(Target t){
    return t==Tempo?"Tempo":trackName[t.owner-1]+(t.param==Param::Gain?" · Gain":" · Mute");
}
QColor color(Target t){return t==Tempo?amber:trackColor[t.owner-1];}
QString valueText(Target t,int value){
    if(t==Tempo)return QString::number(value)+" BPM";
    if(t.param==Param::Mute)return value?"Muted":"Audible";
    return QString::number(value)+"%";
}
}
void Window::automationMenu(QWidget* widget,Target target){
    widget->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(widget,&QWidget::customContextMenuRequested,this,[this,target,widget](QPoint p){
        QMenu menu;
        menu.addAction(song.find(target)?"Edit automation clip…":"Create automation clip…",
                       this,[this,target]{automation(target);});
        if(song.find(target))menu.addAction("Remove automation clip",this,[this,target]{
            edit([&]{std::erase_if(song.automation,[&](auto& a){return a.target==target;});});
        });
        menu.exec(widget->mapToGlobal(p));
    });
}
void Window::automation(Target t){
    auto before=song;
    Song after=before;
    if(!after.find(t) && !after.create(t))return;
    auto& a=*std::find_if(after.automation.begin(),after.automation.end(),[&](auto& a){return a.target==t;});
    auto* def=describe(t);
    QDialog d(this);d.setWindowTitle("Automation • "+title(t));d.setMinimumWidth(496);
    auto v=column(&d,16,10);
    label(v,title(t),color(t),16,true);
    auto list=new QListWidget;list->setObjectName("points");list->setMinimumHeight(155);v->addWidget(list,1);
    auto h=row(bar(v,38),0,8);
    auto ticks=new QSpinBox;ticks->setRange(0,SongTicks);ticks->setSuffix(" ticks");ticks->setObjectName("tick");
    ticks->setAccessibleName("Position in song ticks");h->addWidget(ticks,1);
    auto value=new QSpinBox;value->setRange(def->min,def->max);value->setObjectName("value");h->addWidget(value,1);
    value->setSuffix(t==Tempo?" BPM":def->stepped?"":" %");value->setAccessibleName(title(t));
    auto mode=new QComboBox;mode->addItems({"Linear","Hold"});mode->setEnabled(!def->stepped);
    mode->setAccessibleName("Curve to next point");mode->setObjectName("curve");h->addWidget(mode);
    auto actions=row(bar(v,34),0,7);
    auto add=new QPushButton("Add point"),update=new QPushButton("Update"),remove=new QPushButton("Remove");
    add->setObjectName("add");update->setObjectName("update");
    actions->addWidget(add);actions->addWidget(update);actions->addWidget(remove);actions->addStretch(1);
    auto hint=label(v,"960 ticks per quarter note. Each time can have one point.",dim);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);v->addWidget(buttons);
    int index=0;
    bool filling=false,dirty=false;
    auto fill=[&](int i){
        filling=true;
        index=i;
        auto& k=a.keys[i];ticks->setValue(k.tick);value->setValue(k.value);mode->setCurrentIndex(int(k.hold));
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
            .arg(valueText(t,k.value)).arg(k.tick==SongTicks?"End":k.hold?"Hold":"Linear"));
        }
        fill(i);
    };
    auto put=[&](bool insert) {
        auto copy=a;
        if(!insert)copy.keys.erase(copy.keys.begin()+index);
        auto it=std::lower_bound(copy.keys.begin(),copy.keys.end(),ticks->value(),
            [](auto& k,int v){return k.tick<v;});
        int i=int(it-copy.keys.begin());
        copy.keys.insert(it,{ticks->value(),value->value(),def->stepped||bool(mode->currentIndex())});
        if(!copy.valid()){
            hint->setText("Keep both ends, unique positions and at most 256 points.");return false;
        }
        a=std::move(copy);rebuild(i);hint->setText("Press OK to apply the entire clip.");return true;
    };
    auto mark=[&]{if(!filling)dirty=true;};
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
    rebuild(0);
    if(d.exec()!=QDialog::Accepted)return;
    song=std::move(after);commit(before);changeView(View::Automation);
}
void Lanes::paintEvent(QPaintEvent*){
    QPainter p(this);p.fillRect(rect(),seam);
    p.fillRect(0,0,left,head-1,deck);
    glyph(p,G::Automation,QRectF(11,7,18,18),amber);text(p,QRect(36,0,left-40,head),"Automation",ink,12,true);
    ruler(p,QRect(left,0,width()-left,head),0,SongTicks,w.song.meter);
    for(int i=0;i<7;i++){
        int y=head+(height()-head)*i/7;
        int h=head+(height()-head)*(i+1)/7-y-1;
        auto t=targets[i];auto c=color(t);
        p.fillRect(0,y,left-1,h,deck);p.fillRect(0,y,3,h,c);
        p.fillRect(left,y,width()-left,h,bed);
        text(p,QRect(14,y+3,left-56,h/2),title(t),ink,13,true);
        text(p,QRect(14,y+h/2-3,left-56,h/2),valueText(t,w.song.value(t,w.tick())),c,12,false);
        auto a=w.song.find(t);
        glyph(p,a?G::Draw:G::Add,QRectF(left-33,y+h/2-10,20,20),a?c:dim);
        for(int tick=0;tick<SongTicks;tick+=Step){
            auto pos=w.song.meter.position(tick);if(pos.part)continue;
            int x=left+(width()-left)*tick/SongTicks;
            line(p,x,y,x,y+h,pos.beat==1?grid:slab);
        }
        if(!a)continue;
        auto def=describe(t);
        auto xy=[&](Key k){return QPointF(left+5.+(width()-left-11.)*k.tick/SongTicks,
            y+h-12.-(h-24.)*(k.value-def->min)/(def->max-def->min));};
        p.save();p.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;path.moveTo(xy(a->keys.front()));
        for(size_t j=1;j<a->keys.size();++j){
            auto to=xy(a->keys[j]);
            if(a->keys[j-1].hold)path.lineTo(to.x(),xy(a->keys[j-1]).y());
            path.lineTo(to);
        }
        p.setPen(QPen(c,2));p.drawPath(path);
        path.lineTo(width()-6,y+h);path.lineTo(left+5,y+h);path.closeSubpath();
        auto fill=c;fill.setAlpha(32);p.fillPath(path,fill);
        p.setBrush(bed);
        for(auto& k:a->keys)p.drawEllipse(xy(k),4.,4.);
        p.restore();
    }
    cursorLine(p,QRect(left,0,width()-left,height()),0,SongTicks,w.tick());
}
void Lanes::mousePressEvent(QMouseEvent* e) {
    auto p=e->position().toPoint();
    if(p.y()<head){if(p.x()>=left)w.seek((p.x()-left)*SongTicks/(width()-left));return;}
    if(p.x()<left)w.automation(targets[std::clamp((p.y()-head)*7/(height()-head),0,6)]);
}
void Lanes::mouseDoubleClickEvent(QMouseEvent* e){
    int y=int(e->position().y());
    if(e->position().x()>=left && y>=head)w.automation(targets[std::clamp((y-head)*7/(height()-head),0,6)]);
}
}
