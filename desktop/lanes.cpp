// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "curve_view.hpp"
#include <QMouseEvent>
#include "../project_assets.hpp"
#include "control_lane.hpp"
#include "channels.hpp"
#include "ay_host.hpp"
#include "vst_editor.hpp"
#include "src/devices/native_fields.hpp"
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
// Owns only a gesture. The dialog owns the draft and commits it once.
class CurvePlot final:public QWidget{
    Automation& clip;
    const bool touch;
    int dragIndex=-1,original=0;
    bool bending=false;
    QPoint start;
    QRect plot() const{return rect().adjusted(13,13,-13,-13);}
    QPointF position(const Key& key) const{
        const auto* d=describe(clip.target);const auto r=plot();
        return {r.left()+double(key.tick-clip.first)*(r.width()-1)/(clip.end-clip.first),
                r.bottom()-double(key.value-d->min)*(r.height()-1)/(d->max-d->min)};
    }
    int hit(QPoint point) const{
        int index=-1;
        double best=touch?15:8;
        for(int i=0;i<int(clip.keys.size());++i){
            const auto distance=QLineF(point,position(clip.keys[i])).length();
            if(distance<best){best=distance;index=i;}
        }
        return index;
    }
    int bendAt(QPoint point) const{
        return curves::hitBend(clip,point,touch,[&](const Key& k){return position(k);});
    }
    int time(QPoint p,bool fine) const{
        const int unit=fine?1:Step;
        const double x=double(p.x()-plot().left())/(plot().width()-1);
        return clip.first+unit*int(std::lround(x*(clip.end-clip.first)/unit));
    }
    void moveHandle(QMouseEvent* e){
        if(dragIndex<0)return;
        auto& k=clip.keys[dragIndex];
        const QPoint pos=e->position().toPoint();
        const bool fine=e->modifiers().testFlag(Qt::ShiftModifier);
        if(bending){
            k.tension=original;
            k.tension=curves::bend(clip,dragIndex,pos.y()-start.y(),fine);
        }else{
            const auto* d=describe(clip.target);
            const double level=std::clamp(double(plot().bottom()-pos.y())/(plot().height()-1),0.,1.);
            k.value=d->min+int(std::lround(level*(d->max-d->min)));
            if(bound(clip.target) && clip.info.steps)k.value=clip.info.encode(clip.info.native(k.value));
            if(dragIndex>0 && dragIndex+1<int(clip.keys.size()))
                k.tick=std::clamp(time(pos,fine),clip.keys[dragIndex-1].tick+1,clip.keys[dragIndex+1].tick-1);
        }
        update();
    }
    void mousePressEvent(QMouseEvent* e) override{
        if(dragIndex>=0 || (e->button()!=Qt::LeftButton && e->button()!=Qt::RightButton) || !canEdit())return;
        start=e->position().toPoint();
        int i=hit(start);
        const int bend=i<0?bendAt(start):-1;
        if(e->button()==Qt::RightButton){
            if(i>0 && i+1<int(clip.keys.size())){
                clip.keys.erase(clip.keys.begin()+i);changed(i-1);
            }else if(bend>=0){clip.keys[bend].tension=0;changed(bend);}
            return;
        }
        bending=bend>=0;
        if(bending){i=bend;original=clip.keys[i].tension;}
        else if(i<0){
            const int tick=time(start,e->modifiers().testFlag(Qt::ShiftModifier));
            if(tick<=clip.first || tick>=clip.end)return;
            auto it=std::lower_bound(clip.keys.begin(),clip.keys.end(),tick,
                [](const Key& k,int v){return k.tick<v;});
            i=int(it-clip.keys.begin());
            if(it->tick!=tick){
                if(clip.keys.size()>=256)return;
                clip.keys.insert(it,{tick,0,describe(clip.target)->stepped});
            }
            dragIndex=i;moveHandle(e);
        }
        dragIndex=selected=i;update();
    }
    void mouseMoveEvent(QMouseEvent* e) override{
        const auto pos=e->position().toPoint();
        if(dragIndex>=0)moveHandle(e);
        else setCursor(hit(pos)>=0?Qt::OpenHandCursor:bendAt(pos)>=0?Qt::SizeVerCursor:Qt::CrossCursor);
    }
    void mouseReleaseEvent(QMouseEvent* e) override{
        if(dragIndex<0 || e->button()!=Qt::LeftButton)return;
        if(start!=e->position().toPoint())moveHandle(e);
        dragIndex=-1;changed(selected);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.fillRect(rect(),floorInk);
        const auto r=plot();
        p.setPen(grid);
        for(int i=0;i<=4;++i){
            const int y=r.bottom()-(r.height()-1)*i/4;
            p.drawLine(r.left(),y,r.right(),y);
        }
        int unit=Step;
        while(double(unit)*(r.width()-1)/(clip.end-clip.first)<12.)unit*=2;
        for(int tick=clip.first;tick<=clip.end;tick+=unit){
            const int x=int(position({tick,0,false}).x());
            p.setPen(tick%PPQ?bed:grid);p.drawLine(x,r.top(),x,r.bottom());
        }
        curves::draw(p,clip,[this](const Key& k){return position(k);},color(clip.target),r.bottom(),touch,selected);
    }
public:
    int selected=0;
    std::function<bool()> canEdit;
    std::function<void(int)> changed;
    CurvePlot(Automation& clip,bool touch):clip(clip),touch(touch){
        setObjectName("automationPlot");setAccessibleName("Automation curve");
        setMouseTracking(true);setMinimumHeight(touch?142:120);
        setToolTip("Click to add. Drag circles to move or diamonds to bend. Shift for fine adjustment. Right-click removes a point or resets a bend.");
    }
};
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
void Window::toolbarAutomationAction(bool choose){
    using namespace ayaori::devices;
    const bool mixing=mode==View::Mixer;
    const int bus=mixing?mixer->selectedBus():track;
    const bool present=channelVisible(song,bus);
    const int selected=mixing && present?mixer->selectedInsert():0;
    const auto* strip=present && bus<Master?&song.tracks[bus]:nullptr;

    // Arm the editor of the exact selected instance, not the last opened
    // window. Its CaptureBar still owns cancellation and the first gesture.
    if(!choose && present){
        if(selected && song.rack.bus[bus].find(selected)){editEffect(bus,selected,true);return;}
        if(strip && mixing && strip->externalFx.source.binding){editVstEffect(*this,bus,true);return;}
        if(strip && strip->ay.binding){ay->open(bus,true);return;}
        if(strip && strip->external.binding){editVst(bus,true);return;}
    }
    QMenu menu(this);
    menu.setObjectName("toolbarAutomationMenu");
    const auto add=[&](QMenu& where,Target target,QString label,QString name={}){
        auto* action=where.addAction(label.replace("&","&&"),this,[this,target]{placeAutomation(target);});
        action->setObjectName(name);
    };
    const auto native=[&](QMenu& where,ControlKey key,QString name={}){
        if(auto info=song.control(key))
            add(where,controlTarget(key,info->steps>0),QString::fromStdString(info->name),name);
    };
    add(menu,Tempo,"Tempo","toolbarAutomationTempo");
    if(present){
        auto* channel=menu.addMenu(channelName(song,bus).replace("&","&&"));
        channel->setObjectName("toolbarAutomationChannel");
        native(*channel,stripKey(bus,Native::Gain),"toolbarAutomationGain");
        native(*channel,stripKey(bus,Native::Pan),"toolbarAutomationPan");
        native(*channel,stripKey(bus,Native::Mute),"toolbarAutomationMute");
        native(*channel,ControlKey::make(bus,DeviceKind::SoundFont,uint32_t(Native::Level)));
        if(strip && song.rack.instruments[bus].kinu)
            for(auto p:KinuParams)add(*channel,{p,bus+1},QString::fromWCharArray(describe({p,bus+1})->name));
        if(channel->isEmpty())channel->menuAction()->setEnabled(false);
        if(strip && strip->ay.binding)
            menu.addAction("Capture instrument control…",this,[this,bus]{ay->open(bus,true);});
        if(strip && strip->external.binding)
            menu.addAction("Capture VST3 instrument control…",this,[this,bus]{editVst(bus,true);});
        if(strip && strip->externalFx.source.binding)
            menu.addAction("Capture VST3 effect control…",this,[this,bus]{editVstEffect(*this,bus,true);});
        const auto& chain=song.rack.bus[bus];
        for(int i=0;i<chain.count;++i){
            const auto& slot=chain.entries[i];
            const auto* effect=describeFx(slot.type());
            if(!effect)continue;
            const auto title=QString::fromUtf8(effect->name.data(),qsizetype(effect->name.size())).replace("&","&&");
            const auto text=QString("Slot %1 · %2 — capture control…").arg(chain.row(i)+1).arg(title);
            menu.addAction(text,this,[this,bus,id=slot.id]{editEffect(bus,id,true);});
        }
    }
    menu.exec(toolbarAutomation->mapToGlobal(QPoint(0,toolbarAutomation->height())));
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
    auto* plot=new CurvePlot(a,prefs.touch);
    v->addWidget(plot,2);
    label(v,def->stepped?"Click to add · Drag a point · Right-click to remove · Shift for fine timing":
        "Click to add · Drag circles to move, diamonds to bend · Shift for fine control",dim);
    auto list=new QListWidget;list->setObjectName("points");list->setMinimumHeight(75);v->addWidget(list,1);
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
    auto mode=new Selector;mode->addItems({"Linear","Hold","Bend"});mode->setEnabled(!def->stepped);
    mode->setAccessibleName("Curve to next point");mode->setObjectName("curve");h->addWidget(mode);
    auto tension=positionField("bend",-100,100);
    tension->setSuffix("%");tension->setToolTip("Negative: late rise or fall. Positive: early.");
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
        mode->setCurrentIndex(k.tension?2:int(k.hold));
        mode->setEnabled(!def->stepped && k.tick!=a.end);
        tension->setValue(k.tension);tension->setEnabled(k.tension!=0);
        plot->selected=i;plot->update();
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
            .arg(native?boundValue(a.info,k.value):valueText(t,k.value))
            .arg(k.tick==a.end?"End":k.hold?"Hold":k.tension?QString("Bend %1%").arg(k.tension):"Linear"));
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
        const bool hold=def->stepped || mode->currentIndex()==1;
        const int amount=mode->currentIndex()==2 && time<a.end?tension->value():0;
        copy.keys.insert(it,{time,next,hold,amount});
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
    connect(mode,&QComboBox::currentIndexChanged,&d,[&](int i){
        if(filling)return;
        tension->setEnabled(i==2);
        tension->setValue(i==2?50:0);mark();
    });
    connect(tension,&QSpinBox::valueChanged,&d,mark);
    plot->canEdit=[&]{return !dirty || put(false);};
    plot->changed=[&](int i){rebuild(i);hint->setText("Press OK to apply the entire clip.");};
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
