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
bool tablePaused(const Song& song,Target t){
    if(t.owner<1||t.owner>3||(t.param!=Param::MorphA&&t.param!=Param::MorphB))return false;
    const auto& patch=song.rack.instruments[t.owner-1].kinu;
    return patch&&patch->osc[t.param==Param::MorphB?1:0].sample;
}
QString title(Target t){
    if(isKinu(t.param))return QString::fromWCharArray(describe(t)->name);
    return t==Tempo?"Tempo":trackName[t.owner-1]+(t.param==Param::Gain?" · Gain":" · Mute");
}
QColor color(Target t){return t==Tempo?amber:trackColor[t.owner-1];}
QString valueText(Target t,int value){
    if(t==Tempo)return QString::number(value)+" BPM";
    if(t.param==Param::Cutoff)return QString::number(value)+" Hz";
    if(t.param==Param::Mute)return value?"Muted":"Audible";
    return QString::number(value)+"%";
}
}
Lanes::Lanes(Window& w):Pane(w){
    groups=new QComboBox(this);groups->setGeometry(5,1,left-11,head-2);
    groups->setObjectName("laneGroup");groups->setAccessibleName("Automation view");
    connect(groups,&QComboBox::activated,this,[this](int i){switchGroup(groups->itemData(i).toInt());});
    sync();
}
int Lanes::rows() const{return group?int(KinuParams.size()):int(std::size(targets));}
Target Lanes::targetAt(int i)const{return group?Target{KinuParams[i],group}:targets[i];}
void Lanes::sync(){
    int mask=0;
    for(int i=0;i<3;++i)if(w.song.rack.instruments[i].kinu)mask|=1<<i;
    if(mask==available)return;
    available=mask;
    groups->clear();groups->addItem("Mix and tempo",0);
    for(int i=0;i<3;++i)if(mask&(1<<i))groups->addItem("Kinu  ·  "+trackName[i],i+1);
    groups->setVisible(mask!=0);switchGroup(group);
}
void Lanes::switchGroup(int owner){
    draft.reset();lane=point=-1;
    int i=groups->findData(owner);
    group=i<0?0:owner;groups->setCurrentIndex(std::max(i,0));update();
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
    if(tablePaused(song,t)&&!song.find(t)){
        status->setText("Switch the oscillator to Wavetable to automate Morph.");return;
    }
    auto before=song;
    Song after=before;
    if(!after.find(t) && !after.create(t))return;
    auto& a=*std::find_if(after.automation.begin(),after.automation.end(),[&](auto& a){return a.target==t;});
    auto* def=describe(t);
    QDialog d(this);d.setWindowTitle("Automation • "+title(t));d.setMinimumWidth(580);
    auto v=column(&d,16,10);
    label(v,title(t),color(t),16,true);
    auto list=new QListWidget;list->setObjectName("points");list->setMinimumHeight(155);v->addWidget(list,1);
    auto h=row(bar(v,38),0,8);
    auto positionField=[&](QString id,int lo,int hi){
        auto spin=new QSpinBox;spin->setObjectName(id);spin->setAccessibleName(id);
        spin->setRange(lo,hi);spin->setAlignment(Qt::AlignCenter);
        spin->setMinimumWidth(68);h->addWidget(spin);return spin;
    };
    auto barNumber=positionField("bar",1,SongTicks/Step+1);label(h,":",dim);
    auto beat=positionField("beat",1,32);label(h,":",dim);
    auto ticks=positionField("tick",0,4*PPQ-1);gap(h,2);
    auto value=new QSpinBox;value->setRange(def->min,def->max);value->setObjectName("value");h->addWidget(value,1);
    value->setSuffix(t==Tempo?" BPM":def->stepped?"":t.param==Param::Cutoff?" Hz":" %");value->setAccessibleName(title(t));
    auto mode=new QComboBox;mode->addItems({"Linear","Hold"});mode->setEnabled(!def->stepped);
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
            .arg(valueText(t,k.value)).arg(k.tick==SongTicks?"End":k.hold?"Hold":"Linear"));
        }
        fill(i);
    };
    auto put=[&](bool insert) {
        auto copy=a;
        if(!insert)copy.keys.erase(copy.keys.begin()+index);
        int time=song.meter.tick({barNumber->value(),beat->value(),ticks->value()});
        if(time<0){hint->setText("That position is outside the song or its time signature.");return false;}
        auto it=std::lower_bound(copy.keys.begin(),copy.keys.end(),time,
            [](auto& k,int v){return k.tick<v;});
        int i=int(it-copy.keys.begin());
        copy.keys.insert(it,{time,value->value(),def->stepped||bool(mode->currentIndex())});
        if(!copy.valid()){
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
    rebuild(0);
    if(d.exec()!=QDialog::Accepted)return;
    song=std::move(after);commit(before);lanes->switchGroup(isKinu(t.param)?t.owner:0);changeView(View::Automation);
}
void Lanes::paintEvent(QPaintEvent*){
    QPainter p(this);p.fillRect(rect(),seam);
    p.fillRect(0,0,left,head-1,deck);
    if(!available){glyph(p,G::Automation,QRectF(11,7,18,18),amber);text(p,QRect(36,0,left-40,head),"Automation",ink,12,true); }
    ruler(p,QRect(left,0,width()-left,head),0,SongTicks,w.song.meter);
    for(int i=0;i<rows();i++){
        int y=head+(height()-head)*i/rows();
        int h=head+(height()-head)*(i+1)/rows()-y-1;
        auto t=targetAt(i);const bool held=tablePaused(w.song,t);auto c=held?dim:color(t);
        p.fillRect(0,y,left-1,h,deck);p.fillRect(0,y,3,h,c);
        p.fillRect(left,y,width()-left,h,bed);
        text(p,QRect(14,y+3,left-56,h/2),title(t),held?dim:ink,13,true);
        text(p,QRect(14,y+h/2-3,left-56,h/2),held?QString("Sample mode"):valueText(t,w.song.value(t,w.tick())),c,12,false);
        auto a=draft&&i==lane?&*draft:w.song.find(t);
        if(a||!held)glyph(p,a?G::Draw:G::Add,QRectF(left-33,y+h/2-10,20,20),a?c:dim);
        for(int tick=0;tick<SongTicks;tick+=Step){
            auto pos=w.song.meter.position(tick);if(pos.part)continue;
            int x=left+(width()-left)*tick/SongTicks;
            line(p,x,y,x,y+h,pos.beat==1?grid:slab);
        }
        if(!a)continue;
        auto xy=[&](Key k){return keyPoint(i,k);};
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
QPointF Lanes::keyPoint(int i,Key k) const {
    auto def=describe(targetAt(i));
    int y=head+(height()-head)*i/rows();
    int h=head+(height()-head)*(i+1)/rows()-y-1;
    return {left+5.+(width()-left-11.)*k.tick/SongTicks,
            y+h-12.-(h-24.)*(k.value-def->min)/(def->max-def->min)};
}
void Lanes::mouseMoveEvent(QMouseEvent* e) {
    auto p=e->position();
    if(!draft){
        if(p.x()<left)unsetCursor();
        else setCursor(pointer(p.y()<head?Pointer::Seek:Pointer::Point,devicePixelRatioF()));
        return;
    }
    const auto* def=describe(draft->target);
    auto& key=draft->keys[point];
    double top=keyPoint(lane,{0,def->max,false}).y();
    double bottom=keyPoint(lane,{0,def->min,false}).y();
    key.value=std::clamp(int(std::lround((bottom-p.y())/(bottom-top)*(def->max-def->min)))+def->min,
                         def->min,def->max);
    if(point && point+1<int(draft->keys.size())){
        double x=(p.x()-left-5)/(width()-left-11.);
        auto unit=e->modifiers().testFlag(Qt::ShiftModifier)?1:Step;
        key.tick=std::clamp(int(std::lround(x*SongTicks/unit))*unit,
                              draft->keys[point-1].tick+1,draft->keys[point+1].tick-1);
    }
    auto pos=w.song.meter.position(key.tick);
    w.status->setText(QString("%1   •   %2:%3:%4    %5").arg(title(draft->target))
                      .arg(pos.bar).arg(pos.beat).arg(pos.part).arg(valueText(draft->target,key.value)));
    update();
}
void Lanes::mouseReleaseEvent(QMouseEvent*) {
    if(!draft)return;
    auto edit=std::move(*draft);draft.reset();
    for(auto& a:w.song.automation)if(a.id==edit.id){
        w.edit([&]{a=std::move(edit);});break;
    }
}
void Lanes::mousePressEvent(QMouseEvent* e) {
    auto p=e->position().toPoint();
    if(p.y()<head){if(p.x()>=left)w.seek((p.x()-left)*SongTicks/(width()-left));return;}
    lane=std::clamp((p.y()-head)*rows()/(height()-head),0,rows()-1);
    auto target=targetAt(lane);
    if(e->button()==Qt::RightButton&&w.song.find(target)){
        QMenu menu;
        menu.addAction("Edit automation clip…",this,[this,target]{w.automation(target);});
        menu.addAction("Remove automation clip",this,[this,target]{
            w.edit([&]{std::erase_if(w.song.automation,[&](auto& a){return a.target==target;});});
        });
        menu.exec(e->globalPosition().toPoint());return;
    }
    if(e->button()!=Qt::LeftButton)return;
    if(p.x()<left){w.automation(target);return;}
    if(auto a=w.song.find(target))for(int j=0;j<int(a->keys.size());++j){
        if(QLineF(p,keyPoint(lane,a->keys[j])).length()<10){
            draft=*a;point=j;return;
        }
    }
}
void Lanes::mouseDoubleClickEvent(QMouseEvent* e){
    int y=int(e->position().y());
    if(e->position().x()>=left && y>=head)w.automation(targetAt(std::clamp((y-head)*rows()/(height()-head),0,rows()-1)));
}
}
