// SPDX-License-Identifier: GPL-3.0-only
#include "panel.hpp"
#include "hardware.hpp"
#include "keyboard.hpp"
#include "steps.hpp"
#include <QButtonGroup>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace ay {
using namespace ui;

namespace {
// Keep native spin-box hit testing and accessibility. Paint contrast-safe
// chevrons ourselves: some platform themes draw black arrows on graphite.
class StepBox final : public QSpinBox {
public:
    using QSpinBox::QSpinBox;
protected:
    void paintEvent(QPaintEvent* e) override {
        QSpinBox::paintEvent(e);
        QStyleOptionSpinBox opt;initStyleOption(&opt);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        for(bool up:{true,false}) {
            auto sub=up?QStyle::SC_SpinBoxUp:QStyle::SC_SpinBoxDown;
            auto r=style()->subControlRect(QStyle::CC_SpinBox,&opt,sub,this);
            p.fillRect(r.adjusted(0,0,-1,-1),underMouse() && r.contains(mapFromGlobal(QCursor::pos()))?
                QColor("#404751"):QColor("#2b3038"));
            bool enabled=up?value()<maximum():value()>minimum();
            p.setPen(QPen(QColor(enabled?"#dae0e8":"#69717e"),1.4,Qt::SolidLine,Qt::RoundCap));
            QPointF c=r.center();
            double dy=up?1.4:-1.4;
            p.drawLine(c+QPointF(-2.8,dy),c-QPointF(0,dy));
            p.drawLine(c-QPointF(0,dy),c+QPointF(2.8,dy));
        }
    }
};
}

struct AyPanel::Impl {
    struct Snapshot {
        State data;
        std::array<U,AY_MAX_LANES> patch{};
        std::array<bool,AY_MAX_LANES> edited{};
        bool operator==(const Snapshot&) const=default;
    };
    AyPanel& panel;
    Instance device;
    const AyApi& api;
    bool light;
    QColor accent;
    U channel{},op{};
    Snapshot current,pending;
    std::vector<Snapshot> past,future;
    Chassis* face{};
    Keyboard* keys{};
    QGridLayout* rail{};
    std::vector<QPushButton*> laneButtons;
    QPushButton *undo,*redo,*sound,*sequence,*master,*extra;
    QScrollArea* scroll{};
    QString page="Sound";
    Steps* grid{};
    int columns{},laneCols{};
    std::array<QWidget*,AY_MAX_PARAMS> inputs{};
    std::array<const AyParam*,AY_MAX_PARAMS> params{};

    explicit Impl(AyPanel& owner,const Module& mod):
        panel(owner),device(mod,48000),api(device.api),light(api.lane_count==5),
        accent(light?"#ff8b79":"#7edace") {
        for(U j=0;j<api.param_count;j++) {
            auto& p=api.params[j];
            check(p.id<AY_MAX_PARAMS,"panel parameter ID exceeds range");
            params[p.id]=&p;
        }
        panel.setObjectName("instrument");
        panel.setMinimumSize(360,440);
        panel.setFont(type(12,false));
        panel.setStyleSheet(QString(R"(
#instrument {background:#17191d; color:#e7e9ed;}
#instrument QWidget {color:#e7e9ed;}
#instrument QLabel {background:transparent;color:#c7ccd2;}
#instrument QPushButton {border:none;border-radius:4px;padding:3px 6px;background:#292d34;}
#instrument QPushButton:hover {background:#373d46;}
#instrument QPushButton:checked {color:#141618;background:%1;font-weight:600;}
#instrument QPushButton:disabled {color:#727881;}
#instrument QComboBox,#instrument QSpinBox {border:1px solid #444a53;border-radius:4px;background:#24282e;
    padding:3px 6px; min-height:20px;selection-background-color:%1;selection-color:#101419;}
#instrument QComboBox QAbstractItemView {background:#22262d;color:#eef2f5;selection-background-color:%1;selection-color:#141619;}
#instrument QSpinBox:focus,#instrument QPushButton:focus,#instrument QComboBox:focus {border:1px solid %1;}
#instrument QComboBox#cartridge {background:transparent;border:none;padding:0;min-height:0;}
#instrument QScrollArea {border:0;background:#17191d;}
#instrument QScrollBar:vertical {width:9px;background:#191c20;}
#instrument QScrollBar::handle:vertical {background:#515864;border-radius:4px;min-height:14px;}
#instrument QScrollBar::add-line:vertical,#instrument QScrollBar::sub-line:vertical {height:0;}
)").arg(accent.name()));
        auto* layout=new QVBoxLayout(&panel);
        layout->setContentsMargins(6,7,6,6);layout->setSpacing(2);
        rail=new QGridLayout;rail->setContentsMargins(8,0,8,0);rail->setSpacing(3);
        layout->addLayout(rail);
        const U starts[2][10]={{1,2,6,9,15},{1,2,3,4,6,7,9,10,9,11}};
        for(U i=0;i<api.lane_count;i++) {
            U preset=starts[light?0:1][i];
            check(api.patch(device.data,i,preset)==AY_OK,"missing initial patch");
            current.patch[i]=preset;
            QString caption=name(api.lanes[i].name);
            if(!light && i==5) caption="FM 6";
            if(!light && i==9) caption="Noise";
            auto* b=button(caption,"lane"+QString::number(i),true);
            b->setToolTip(name(api.lanes[i].name)+"  ·  MIDI "+QString::number(i+1));
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            b->setMinimumWidth(38);
            laneButtons.push_back(b);
            QObject::connect(b,&QPushButton::clicked,&panel,[this,i]{select(i);});
        }
        current.data=device.save();
        face=new Chassis(mod,light,&panel);layout->addWidget(face);
        auto* nav=new QHBoxLayout;nav->setContentsMargins(8,0,8,0);nav->setSpacing(3);
        layout->addLayout(nav);
        auto tab=[&](QString text) {
            auto* b=button(text,text.toLower(),true);
            nav->addWidget(b);
            QObject::connect(b,&QPushButton::clicked,&panel,[this,b]{page=b->text();detail();});
            return b;
        };
        sound=tab("Sound");sequence=tab("Steps");extra=tab("Operators");master=tab("Clock");
        nav->addStretch();
        undo=button("↶","undo");redo=button("↷","redo");
        for(auto* b:{undo,redo}){
            b->setFixedWidth(30);b->setFont(type(18));
            nav->addWidget(b);
        }
        undo->setToolTip("Undo (Ctrl+Z)");redo->setToolTip("Redo (Ctrl+Shift+Z)");
        undo->setAccessibleName("Undo");redo->setAccessibleName("Redo");
        QObject::connect(undo,&QPushButton::clicked,&panel,[this]{history(past,future);});
        QObject::connect(redo,&QPushButton::clicked,&panel,[this]{history(future,past);});
        for(bool reverse:{false,true}) {
            auto* sc=new QShortcut(QKeySequence(reverse?QKeySequence::Redo:QKeySequence::Undo),&panel);
            sc->setContext(Qt::WidgetWithChildrenShortcut);
            QObject::connect(sc,&QShortcut::activated,&panel,[this,reverse]{(reverse?redo:undo)->click();});
        }
        scroll=new QScrollArea(&panel);scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setMinimumHeight(78);layout->addWidget(scroll,1);
        keys=new Keyboard(accent,&panel);layout->addWidget(keys);
        keys->play=[this](int midi){if(panel.audition) panel.audition(U(midi),false);};
        QObject::connect(face->slot,&QComboBox::activated,&panel,[this](int index){
            auto id=face->slot->itemData(index).toUInt();
            if(!id) return;
            begin();
            if(api.patch(device.data,channel,id)==AY_OK){
                current.patch[channel]=id;current.edited[channel]=false;
                commit();select(channel);
                if(panel.audition)panel.audition(defaultKey(),false);
            }
        });
        QObject::connect(face->play,&QPushButton::clicked,&panel,[this]{
            if(panel.audition)panel.audition(defaultKey(),true);
        });
        QObject::connect(face->halt,&QPushButton::clicked,&panel,[this]{if(panel.stop)panel.stop();});
        for(auto* dial:face->knobs) {
            QObject::connect(dial,&QAbstractSlider::sliderPressed,&panel,[this]{begin();});
            QObject::connect(dial,&QAbstractSlider::sliderReleased,&panel,[this]{commit();});
            QObject::connect(dial,&QAbstractSlider::valueChanged,&panel,[this,dial]{
                if(!dial->isSliderDown()) begin();
                edit(dial->parameter->id,dial->units());
                if(!dial->isSliderDown())commit();
            });
        }
        fit(panel.width());
        select(0);
    }
    U defaultKey() const {return light && channel==4 ? 36 : 60;}
    QPushButton* button(QString label,QString object,bool checkable=false) {
        auto* b=new QPushButton(label,&panel);
        b->setObjectName(object);b->setCheckable(checkable);b->setFixedHeight(29);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    }
    void fit(int width) {
        auto next=(!light && width>=610)?10:5;
        if(laneCols!=next) {
            laneCols=next;
            for(int j=0;j<int(laneButtons.size());j++) rail->addWidget(laneButtons[j],j/laneCols,j%laneCols);
        }
        face->setFixedHeight(qRound((width-12)*520./1200));
        next=width<480?2:width<680?3:4;
        if(columns!=next) {columns=next;if(scroll && scroll->widget()) detail();}
    }
    bool supported(U id) const {
        auto* p=params[id];
        return p && (!p->lanes || p->lanes&(1u<<channel));
    }
    U target(U id) const {return params[id]->lanes?channel:AY_GLOBAL;}
    float get(U id) const {
        float v=0;check(supported(id) && api.get(device.data,target(id),id,&v)==AY_OK,"bad panel binding");return v;
    }
    void begin(){pending=current;}
    void commit() {
        current.data=device.save();
        if(current!=pending) {
            if(past.size()>=64)past.erase(past.begin());
            past.push_back(pending);future.clear();
            if(panel.changed)panel.changed(current.data);
        }
        sync();
    }
    void history(std::vector<Snapshot>& from,std::vector<Snapshot>& to) {
        if(from.empty())return;
        auto& next=from.back();
        if(api.load(device.data,next.data.data(),U(next.data.size()))!=AY_OK)return;
        to.push_back(current);current=next;from.pop_back();
        select(channel);
        if(panel.changed)panel.changed(current.data);
    }
    void edit(U id,float value) {
        if(value==get(id))return;
        if(api.set(device.data,target(id),id,value)!=AY_OK)return;
        if(target(id)!=AY_GLOBAL)current.edited[channel]=true;
        sync();
    }
    void select(U lane) {
        if(lane>=api.lane_count)return;
        channel=lane;
        for(U i=0;i<api.lane_count;i++)laneButtons[i]->setChecked(i==lane);
        keys->reset(light && channel==4?36:48);
        QSignalBlocker block(face->slot);
        face->slot->clear();
        if(!current.patch[lane]) face->slot->addItem("User patch",0u);
        for(U j=0;j<api.patch_count;j++) {
            auto& p=api.patches[j];
            if(p.lanes&(1u<<lane))face->slot->addItem(name(p.name),p.id);
        }
        face->slot->setCurrentIndex(face->slot->findData(current.patch[lane]));
        face->slot->setToolTip(name(api.lanes[lane].name)+" cartridge  ·  choose a preset");
        extra->setText(light?"Pads":"Operators");
        extra->setVisible(light?lane==4:lane<6 && (lane!=5 || !get(10)));
        if(page=="Pads" || page=="Operators")page=extra->isHidden()?"Sound":extra->text();
        detail();
    }
    void sync() {
        bool pcm=!light && channel==5 && get(10)>0;
        if(!light) {
            float mode=0;
            check(api.get(device.data,5,10,&mode)==AY_OK,"missing DAC mode");
            laneButtons[5]->setText(mode>0?"DAC":"FM 6");
        }
        undo->setEnabled(!past.empty());redo->setEnabled(!future.empty());
        auto* slot=face->slot;
        int idx=slot->currentIndex();
        if(idx>=0 && current.patch[channel]) {
            for(U j=0;j<api.patch_count;j++) if(api.patches[j].id==current.patch[channel]){
                QString caption=name(api.patches[j].name)+(current.edited[channel]?" *":"");
                if(caption!=slot->currentText())slot->setItemText(idx,caption);
            }
        }
        auto assign=[&](int pos,U id,QString title) {
            face->knobs[pos]->assign(*params[id],get(id),title);
        };
        assign(0,1,"OUTPUT");
        if(light) {
            if(channel<2) {assign(1,4,"DUTY");assign(2,13,"LEVEL");}
            if(channel==2) {assign(1,15,"LINEAR");assign(2,14,"LENGTH");}
            if(channel==3) {assign(1,16,"PERIOD");assign(2,13,"LEVEL");}
            if(channel==4) {assign(1,10,"RATE");assign(2,12,"DAC");}
        } else {
            if(pcm) {assign(1,11,"PCM RATE");assign(2,12,"LOOP");}
            else if(channel<6) {assign(1,5,"ALGORITHM");assign(2,6,"FEEDBACK");}
            else if(channel<9) {assign(1,13,"LEVEL");assign(2,121,"SPEED");}
            else {assign(1,15,"CLOCK");assign(2,13,"LEVEL");}
        }
        assign(3,120,"STEPS");
        for(U id=1;id<AY_MAX_PARAMS;++id) if(inputs[id] && supported(id)) {
            auto* field=inputs[id];
            QSignalBlocker lock(field);
            if(auto* box=qobject_cast<QComboBox*>(field))box->setCurrentIndex(int(get(id)-params[id]->minimum));
            else if(auto* spin=qobject_cast<QSpinBox*>(field))
                spin->setValue(qRound(get(id)*(id==1?100:1)));
        }
        if(grid)grid->update();
    }
    void sample() {
        auto path=QFileDialog::getOpenFileName(&panel,"Load sample",{},light?"DPCM (*.dmc)":"Unsigned 8-bit PCM (*.raw *.pcm)");
        if(path.isEmpty())return;
        QFile file(path);
        if(file.open(QIODevice::ReadOnly) && file.size()>0 && file.size()<=api.max_sample_bytes) {
            auto bytes=file.read(api.max_sample_bytes);
            begin();
            if(bytes.size()==file.size() && api.sample(device.data,
                reinterpret_cast<const uint8_t*>(bytes.constData()),U(bytes.size()))==AY_OK) {
                current.edited[channel]=true;commit();return;
            }
        }
        QMessageBox::warning(&panel,"Sample not changed",light?
            "Use a 1 + 16n byte DMC sample, up to 4081 bytes.":"Use unsigned 8-bit mono PCM, 1–65536 bytes.");
    }
    void detail() {
        inputs.fill(nullptr);grid=nullptr;
        if(auto* old=scroll->takeWidget()) {old->hide();old->deleteLater();}
        auto* body=new QWidget;
        body->setObjectName("detail");body->setStyleSheet("#detail {background:#17191d;}");
        auto* layout=new QVBoxLayout(body);layout->setContentsMargins(9,4,9,3);layout->setSpacing(4);
        for(auto* b:{sound,sequence,extra,master}) b->setChecked(b->text()==page);
        if(page=="Operators") {
            auto* row=new QHBoxLayout;
            for(U i=0;i<4;i++) {
                auto* b=button("OP "+QString::number(i+1),"operator"+QString::number(i+1),true);
                b->setChecked(op==i);row->addWidget(b);
                QObject::connect(b,&QPushButton::clicked,&panel,[this,i]{op=i;detail();});
            }
            layout->addLayout(row);
        }
        auto* fields=new QGridLayout;fields->setVerticalSpacing(3);fields->setHorizontalSpacing(8);
        layout->addLayout(fields);
        auto field=[&](const AyParam& p,int slot) {
            auto* column=new QWidget(body);
            auto* v=new QVBoxLayout(column);v->setContentsMargins(0,0,0,0);v->setSpacing(2);
            auto* title=new QLabel(name(p.name),column);
            title->setFont(type(11));v->addWidget(title);
            auto onEdit=[this,id=p.id](float val) {
                begin();edit(id,val);commit();
                if(!light && id==10) QTimer::singleShot(0,&panel,[this]{select(channel);});
            };
            QWidget* input;
            if(p.labels) {
                auto* box=new QComboBox(column);
                box->addItems(name(p.labels).split('|'));box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                QObject::connect(box,&QComboBox::activated,&panel,[onEdit,min=p.minimum](int idx){onEdit(min+idx);});
                input=box;
            } else {
                auto* spin=new StepBox(column);spin->setKeyboardTracking(false);
                int factor=p.id==1?100:1;
                spin->setRange(qRound(p.minimum*factor),qRound(p.maximum*factor));
                if(p.id==1)spin->setSuffix(" %");
                if(name(p.name)=="Multiplier")spin->setSuffix("×");
                if(p.id==121 || name(p.name)=="PCM Hz")spin->setSuffix(" Hz");
                if(name(p.name)=="PCM Hz")spin->setSingleStep(100);
                if(p.minimum==0 && (!pretty(p,0).startsWith("0") || name(p.name)=="Multiplier"))
                    spin->setSpecialValueText(pretty(p,0));
                QObject::connect(spin,&QSpinBox::valueChanged,&panel,[onEdit,factor](int x){onEdit(float(x)/factor);});
                input=spin;
            }
            input->setObjectName("param"+QString::number(p.id));
            input->setAccessibleName(name(p.name));
            auto tip=name(p.name)+"  ·  "+QString::number(p.minimum)+" … "+QString::number(p.maximum);
            if(p.id==1)tip="Output level  ·  0 … 100 %";
            if(light && p.id>=24 && p.id<=27)tip+="  ·  16 inherits the channel bit rate";
            if(light && p.id==16)tip+="  ·  16 selects the period by MIDI key";
            if(light && p.id==18)tip+="  ·  choose this before loading a DMC sample";
            if(!light && p.id==16)tip+="  ·  operator bits 1, 2, 4 and 8";
            if(p.id==122)tip+="  ·  0 plays once, other values are 1-based steps";
            input->setToolTip(tip);
            title->setBuddy(input);inputs[p.id]=input;v->addWidget(input);
            fields->addWidget(column,slot/columns,slot%columns);
        };
        bool pcm=!light && channel==5 && get(10)>0;
        int count=0;
        for(U j=0;j<api.param_count;j++) {
            auto& p=api.params[j];
            if(!supported(p.id) || (p.flags&AY_MACRO))continue;
            const auto group=name(p.group);
            if(page=="Steps" && group=="Sequence")field(p,count++);
            if(page=="Clock" && group=="Master")field(p,count++);
            if(page=="Pads" && group=="Pads")field(p,count++);
            if(page=="Operators" && group==QString("OP %1").arg(op+1))field(p,count++);
            if(page=="Sound" && (group=="Tone" || group=="Sweep" || group=="PSG" ||
                (group=="FM" && (!pcm || p.id==9)) ||
                (group=="Sample" && (light || pcm || p.id==10))))field(p,count++);
        }
        for(int i=0;i<columns;i++) fields->setColumnStretch(i,1);
        if(page=="Steps") {
            grid=new Steps(accent,body);
            grid->value=[this](U id){return get(id);};
            grid->begin=[this]{begin();};
            grid->commit=[this]{commit();};
            grid->set=[this](U id,int val){edit(id,float(val));};
            auto lane=[this](U id){return supported(id)?params[id]:nullptr;};
            grid->bind(lane(128),lane(144),pcm?nullptr:lane(160));
            layout->addWidget(grid);
        }
        if(page=="Sound" && ((light && channel==4)||pcm)) {
            auto* load=button(light?"Load DMC into selected pad…":"Load unsigned 8-bit PCM…","sample");
            layout->addWidget(load);
            QObject::connect(load,&QPushButton::clicked,&panel,[this]{sample();});
        }
        layout->addStretch();scroll->setWidget(body);sync();
    }
};

AyPanel::AyPanel(const Module& m,QWidget* parent):QWidget(parent),d(std::make_unique<Impl>(*this,m)) {}
AyPanel::~AyPanel()=default;
AyPanel::State AyPanel::state() const {return d->current.data;}
bool AyPanel::restore(std::span<const uint8_t> bytes) {
    if(bytes.size()>AY_MAX_STATE || d->api.load(d->device.data,bytes.data(),U(bytes.size()))!=AY_OK)return false;
    d->begin();d->current.patch.fill(0);d->current.edited.fill(false);
    d->commit();d->select(d->channel);return true;
}
void AyPanel::select(U lane){d->select(lane);}
U AyPanel::lane() const{return d->channel;}
void AyPanel::resizeEvent(QResizeEvent* e){QWidget::resizeEvent(e);if(d)d->fit(e->size().width());}
}
