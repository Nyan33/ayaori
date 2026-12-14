// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "kinu_fx_panel.hpp"
#include "src/devices/kinu_fx_dsp.hpp"
#include <QComboBox>
#include <QFutureWatcher>
#include <QListWidget>
#include <QPainterPath>
#include <QStackedWidget>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <cmath>
#include <numbers>

namespace ui {
namespace hardware=ayaori::devices::ui;
using ayaori::devices::KinuFxTypes;
namespace {
QString asText(std::string_view text){return QString::fromUtf8(text.data(),qsizetype(text.size()));}
}

// A controlled test signal, not a fictional live meter. Only the selected
// effect is measured. All synthesis/measurement runs outside UI and audio.
// At most one probe per editor is active; a drag coalesces intermediate jobs.
class KinuFxPanel::Probe final:public QWidget {
    static constexpr int bins=640;
    struct Data{
        Insert settings;
        std::array<float,bins> dry{},wet{};
        bool success=false;
    };
    QFutureWatcher<Data> watcher;
    Data measured;
    Insert queued;
    bool running=false;
    static Data measure(Insert fx){
        Data result;result.settings=fx;
        try{
            constexpr int rate=48000,frames=rate*9/4;
            std::vector<float> signal(frames*2);
            const double tau=2*std::numbers::pi;
            for(int i=0;i<frames;++i){
                const double t=double(i)/rate;
                if(t>=.32)continue;
                const double env=std::min(t/.002,1.)*std::exp(-t*16.)*std::min(1.,(.32-t)/.03);
                const double a=.65*std::sin(tau*196*t)+.18*std::sin(tau*588*t)+.14*std::sin(tau*6077*t);
                signal[i*2]=float(env*a);
                signal[i*2+1]=float(env*(.65*a+.25*std::sin(tau*197*t)));
            }
            auto peak=[&](auto& dest){
                for(int i=0;i<frames;++i){
                    auto& point=dest[i*bins/frames];
                    point=std::max({point,std::abs(signal[i*2]),std::abs(signal[i*2+1])});
                }
            };
            peak(result.dry);
            Chain rack;rack.count=1;rack.next=fx.id+1;rack.slotsByOrder.front()=fx;
            ayaori::devices::KinuChain dsp;dsp.prepare(rack,rate);
            dsp.process(ayaori::ClockMap{},0,frames,signal.data());peak(result.wet);
            result.success=true;
        }catch(...){}
        return result;
    }
    void schedule(){
        if(running||!queued.id||!isVisible())return;
        if(measured.success&&measured.settings==queued){setProperty("ready",true);update();return;}
        running=true;setProperty("ready",false);
        watcher.setFuture(QtConcurrent::run([slot=queued]{return measure(slot);}));
    }
    void showEvent(QShowEvent*) override{schedule();}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        QRectF r=QRectF(rect()).adjusted(2,2,-2,-2);hardware::well(p,r);
        auto head=r.adjusted(10,4,-10,0);head.setHeight(18);
        text(p,head,"Input",dim,12,true);text(p,head.adjusted(51,0,0,0),"Output",sea,12,true);
        text(p,head,"Reference pluck    ·    dBFS",dim,11,false,Qt::AlignVCenter|Qt::AlignRight);
        auto graph=r.adjusted(43,27,-14,-23);
        if(graph.width()<=5||graph.height()<=5)return;
        auto at=[&](double v){return graph.bottom()-graph.height()*v;};
        for(int i=0;i<=4;++i){
            const auto y=at(1.-i*.25);
            p.setPen(QColor("#303940"));p.drawLine(QPointF(graph.left(),y),QPointF(graph.right(),y));
            text(p,QRectF(0,y-8,36,16),QString::number(-15*i),dim,11,false,Qt::AlignRight|Qt::AlignVCenter,true);
        }
        for(int t=0;t<=2000;t+=250){
            const auto x=graph.left()+graph.width()*t/2250.;
            p.setPen(QColor("#293035"));p.drawLine(QPointF(x,graph.top()),QPointF(x,graph.bottom()));
            if(t%500==0||graph.width()>590)text(p,QRectF(x-24,graph.bottom()+2,48,17),
                t==2000?"2 s":QString::number(t*.001,'g',3),dim,10,false,Qt::AlignCenter,true);
        }
        if(!measured.success||measured.settings.id!=queued.id)return;
        p.setClipRect(graph.adjusted(0,-2,0,0));
        auto curve=[&](auto& peaks,QColor c){
            QPainterPath path;path.moveTo(graph.bottomLeft());
            for(int i=0;i<bins;++i){
                double level=std::clamp(1.+std::log10(std::max(1.e-5,double(peaks[i])))/3.,0.,1.);
                path.lineTo(graph.left()+graph.width()*i/(bins-1),at(level));
            }
            path.lineTo(graph.bottomRight());
            p.strokePath(path,QPen(c,1.5));
            c.setAlpha(38);p.fillPath(path,c);
        };
        curve(measured.dry,dim);curve(measured.wet,sea);
    }
public:
    Probe(){
        setObjectName("kinuProbe");setMinimumSize(240,150);
        setToolTip("One reference pluck through the selected insert, including its Mix and bypass, at 48 kHz. Not a live meter.");
        connect(&watcher,&QFutureWatcher<Data>::finished,this,[this]{
            measured=watcher.result();running=false;
            setProperty("ready",measured.success&&measured.settings==queued);
            update();if(queued!=measured.settings)schedule();
        });
    }
    void set(Insert slot){
        if(slot!=queued){
            queued=slot;
            setProperty("ready",measured.success&&measured.settings==queued);
            update();
        }
        schedule();
    }
};

KinuFxPanel::KinuFxPanel(Sound& sound,Edits controls):patch(sound),edits(std::move(controls)){
    setObjectName("kinuFxPanel");
    auto body=row(this,0,7);
    auto* list=new QWidget;
    auto left=column(list,6,6);body->addWidget(list,30);
    auto labelRow=new QHBoxLayout;left->addLayout(labelRow);
    label(labelRow,"Instrument FX",amber,15,true);labelRow->addStretch();
    count=label(labelRow,"",dim,12,true);
    auto top=new QHBoxLayout;top->setSpacing(4);left->addLayout(top);
    catalog=new Selector;catalog->setObjectName("kinuEffect");
    catalog->setAccessibleName("Instrument effect to add");
    for(auto& spec:KinuFxTypes)catalog->addItem(asText(spec.name));
    top->addWidget(catalog,1);
    add=button(top,G::Add,"Insert effect",[this]{
        change([&](auto& rack){selected=rack.append(catalog->currentIndex()+1);});
    },32);add->setObjectName("kinuAddFx");
    order=new QListWidget;order->setObjectName("kinuOrder");
    order->setAccessibleName("Kinu effect order");
    order->setToolTip("Drag to reorder. Uncheck an effect to bypass it.");
    order->setDragDropMode(QAbstractItemView::InternalMove);order->setDefaultDropAction(Qt::MoveAction);
    order->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    order->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    order->setEditTriggers(QAbstractItemView::NoEditTriggers);
    order->setStyleSheet("QListWidget{background:#1b1f23;border:1px solid #111419;}"
                         "QListWidget::item{border-bottom:1px solid #30353d;padding:4px;}"
                         "QListWidget::item:selected{background:#473824;color:#ffca80;}");
    left->addWidget(order,1);
    auto lower=new QHBoxLayout;left->addLayout(lower);
    auto arrow=[&](bool earlier){
        auto* button=new QToolButton;button->setAutoRaise(true);
        button->setObjectName(earlier?"kinuEarlier":"kinuLater");
        button->setToolTip(earlier?"Move earlier":"Move later");button->setAccessibleName(button->toolTip());
        button->setFixedSize(38,33);button->setArrowType(earlier?Qt::UpArrow:Qt::DownArrow);
        connect(button,&QToolButton::clicked,this,[this,earlier]{moveSelected(earlier?-1:1);});
        lower->addWidget(button);return button;
    };
    up=arrow(true);down=arrow(false);lower->addStretch();
    remove=button(lower,G::Clear,"Remove selected effect",[this]{
        change([this](auto& rack){
            auto pos=rack.index(selected);
            if(!rack.remove(selected))return;
            selected=rack.count?rack.slotsByOrder[std::min(pos,rack.count-1)].id:0;
        });
    },32);remove->setObjectName("kinuRemoveFx");
    connect(order,&QListWidget::currentRowChanged,this,[this](int index){
        if(!pending&&index>=0&&index<patch.fx.count){
            selected=order->item(index)->data(Qt::UserRole).toInt();refresh();
        }
    });
    connect(order,&QListWidget::itemChanged,this,[this](QListWidgetItem* item){
        if(pending)return;
        auto id=item->data(Qt::UserRole).toInt();
        change([&](auto& fx){
            auto pos=fx.index(id);if(pos>=0)fx.slotsByOrder[pos].enabled=item->checkState()==Qt::Checked;
        });
    });
    connect(order->model(),&QAbstractItemModel::rowsAboutToBeMoved,this,[this]{pending=true;});
    connect(order->model(),&QAbstractItemModel::rowsMoved,this,[this](const QModelIndex&,int from,int,
                                                                    const QModelIndex&,int to){
        int pos=to>from?to-1:to;
        int id=order->item(pos)->data(Qt::UserRole).toInt();
        QTimer::singleShot(0,this,[this,id,pos]{
            pending=false;
            change([this,id,pos](auto& fx){if(fx.move(id,pos))selected=id;});
        });
    });
    empty=new QLabel("Choose an effect and press +");empty->setAlignment(Qt::AlignCenter);
    empty->setStyleSheet("color:#aab1bb;background:#1f2227;");body->addWidget(empty,70);
    inspector=new QWidget;inspector->setObjectName("kinuInspector");inspector->setAttribute(Qt::WA_StyledBackground);
    inspector->setStyleSheet("#kinuInspector{background:#24282e;border-top:1px solid #41454d;}");
    auto right=column(inspector,8,7);body->addWidget(inspector,70);
    auto header=new QHBoxLayout;right->addLayout(header);
    power=button(header,G::Sound,"Enable or bypass this effect",[this]{
        change([this](auto& rack){int i=rack.index(selected);if(i<0)return;auto& slot=rack.slotsByOrder[i];slot.enabled=!slot.enabled;});
    },34,true);power->setObjectName("kinuFxPower");power->setCheckable(true);
    title=label(header,"",ink,18,true);header->addStretch();
    probe=new Probe;right->addWidget(probe,6);
    pages=new QStackedWidget;right->addWidget(pages,4);prepareKnobs();refresh();
}
void KinuFxPanel::change(const std::function<void(Chain&)>& fn){
    auto before=patch.fx;auto next=before;fn(next);
    if(before==next||!next.valid()){refresh();return;}
    edits.begin();patch.fx=next;edits.commit();
}
void KinuFxPanel::moveSelected(int delta){
    change([&](auto& fx){fx.move(selected,fx.index(selected)+delta);});
}
void KinuFxPanel::updateDraft(int typeIndex){
    auto& working=drafts[typeIndex];
    if(working.id!=selected||pages->currentIndex()!=typeIndex)return;
    int i=patch.fx.index(working.id);
    if(i>=0&&working.valid())patch.fx.slotsByOrder[i]=working;
}
void KinuFxPanel::prepareKnobs(){
    for(int i=0;i<int(std::size(KinuFxTypes));++i){
        auto& working=drafts[i];
        working.type=i+1;working.mix=KinuFxTypes[i].mix;
        for(int k=0;k<4;++k)working.params[k]=KinuFxTypes[i].knobs[k].initial;
        auto panel=new QWidget;auto strip=row(panel,0,3);pages->addWidget(panel);
        auto control=[&](int& value,hardware::DialSpec spec,QString id){
            Edits e{[this]{edits.begin();},[this,i]{updateDraft(i);edits.paint();},
                    [this,i]{updateDraft(i);edits.commit();},[this]{edits.cancel();}};
            auto* dial=new hardware::Dial(value,std::move(spec),std::move(e));
            dial->setObjectName("kinuFx"+QString::number(i+1)+id);
            dial->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
            dial->setMinimumSize(68,99);
            strip->addWidget(dial,1);knobs.push_back(dial);
        };
        auto& fx=KinuFxTypes[i];
        for(int k=0;k<4;++k){
            const auto& d=fx.knobs[k];
            control(working.params[k],{asText(d.name),d.minimum,d.maximum,d.initial,double(d.scale),asText(d.unit),d.log},
                    "P"+QString::number(k+1));
        }
        control(working.mix,{"Mix",0,100,fx.mix,1," %"},"Mix");
    }
}
void KinuFxPanel::refresh(){
    if(pending)return;
    const auto& rack=patch.fx;
    int pos=rack.index(selected);if(pos<0&&rack.count>0){pos=0;selected=rack.slotsByOrder[0].id;}
    const QSignalBlocker blocker(order);
    while(order->count()>rack.count)delete order->takeItem(order->count()-1);
    for(int i=0;i<rack.count;++i){
        auto item=i<order->count()?order->item(i):new QListWidgetItem(order);
        auto& fx=rack.slotsByOrder[i];
        item->setFlags((item->flags()|Qt::ItemIsUserCheckable|Qt::ItemIsDragEnabled)&~Qt::ItemIsDropEnabled);
        item->setSizeHint({124,36});item->setData(Qt::UserRole,fx.id);
        item->setText(QString("%1   %2    %3").arg(i+1,2,10,QChar('0')).arg(asText(fx.spec().name))
                      .arg(fx.enabled?QString::number(fx.mix)+"%":"Off"));
        item->setCheckState(fx.enabled?Qt::Checked:Qt::Unchecked);
        item->setForeground(fx.enabled?ink:low);
    }
    order->setCurrentRow(pos);
    count->setText(QString("%1 / %2").arg(rack.count).arg(Chain::capacity));
    add->setEnabled(rack.count<Chain::capacity&&rack.next<Insert::maxId);
    up->setEnabled(pos>0);down->setEnabled(pos>=0&&pos+1<rack.count);remove->setEnabled(pos>=0);
    inspector->setVisible(pos>=0);empty->setVisible(pos<0);
    if(pos<0){selected=0;return;}
    auto& working=drafts[rack.slotsByOrder[pos].type-1];
    working=rack.slotsByOrder[pos];
    auto name=asText(working.spec().name);
    title->setText(name+(working.enabled?"":"     ·     Bypass"));
    pages->setCurrentIndex(working.type-1);pages->setEnabled(working.enabled);
    power->setChecked(working.enabled);
    for(auto* knob:knobs)if(knob->isVisible())knob->update();
    probe->set(working);
}
bool KinuFxPanel::cancelGesture(){
    for(auto* knob:knobs)if(knob->cancelGesture())return true;
    return false;
}
} // namespace ui
