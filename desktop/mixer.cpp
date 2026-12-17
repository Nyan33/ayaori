// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
#include "audio_editor.hpp"
#include "audio_clip_view.hpp"
#include "ay_host.hpp"
#include "library.hpp"
#include "channels.hpp"
#include "control_lane.hpp"
#include "effect_editor.hpp"
#include "vst_editor.hpp"
#include <QScrollArea>
#include <QPainterPath>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QTextDocument>
#include <QInputDialog>
#include "browser.hpp"
#include "catalog_view.hpp"
#include "console.hpp"
#include "analyzer.hpp"
#include "src/devices/ui/device_rack.hpp"
#include "src/devices/ui/finish_art.hpp"
#include "studio_finish.hpp"
#include <QCheckBox>
#include <QPushButton>
#include <QResizeEvent>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
QString sourceLabel(const Song& song,int index){
    if(index>=devices::Master || index<0)return {};
    const auto& tr=song.tracks[index];
    const auto& inst=song.rack.instruments[index];
    if(inst.midiPort)return QString("MIDI Out · Port %1").arg(inst.midiPort);
    if(tr.ay.binding)return QString::fromStdString(tr.ay.binding->id);
    if(tr.external.binding)return "VST3";
    if(inst.enabled && inst.kinu)return "Kinu";
    if(inst.enabled && inst.font)return QString::fromStdString(inst.font->name());
    if(tr.emptyAudio)return "Audio · Empty";
    if(tr.sample.region){
        switch(tr.sample.region->mode){
        case AudioMode::Stretch:return "Audio · Stretch";
        case AudioMode::Resample:return "Audio · Resample";
        case AudioMode::Vocal:return "Audio · Vocal";
        }
    }
    if(tr.sample.data)return QString("WAV · Root %1").arg(noteName(tr.sample.rootKey));
    switch(tr.source(index)){
    case 0:return "Drum kit";
    case 1:return "Bass";
    default:return "Lead";
    }
}
class StereoMeter final:public QWidget{
public:
    float now[2]{},peak[2]{};
    StereoMeter(){
        setMinimumWidth(28);setMaximumWidth(44);
        setToolTip("Stereo peak / hold in dBFS");
        setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Expanding);
    }
    void clear(){now[0]=now[1]=peak[0]=peak[1]=0;update();}
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        int left=width()/2-11,top=8,h=height()-17;
        int n=(h-4)/4;
        p.setPen(QColor("#464c55"));p.setBrush(QColor("#111417"));
        p.drawRoundedRect(left-3,top-4,27,h+5,3,3);
        auto led=[&](float v){return int(n*std::clamp((20*std::log10(std::max(.00001f,v))+60.)/60.,0.,1.));};
        // The level scale is always under smoked glass.
        const auto warning=deck.lightness()>127?QColor("#ffb85a"):amber;
        const auto marker=deck.lightness()>127?QColor("#eef0f3"):ink;
        for(int c=0;c<2;++c){
            int count=led(now[c]),maximum=led(peak[c]);
            for(int i=0;i<n;++i){
                bool hot=i>=n-1,warm=i>=n*9/10;
                QColor color=hot?red:warm?warning:sea;
                if(i==maximum-1)color=peak[c]>=1.f?red:marker;
                else if(i>=count)color=QColor("#232a2e");
                p.fillRect(left+c*12,top+(n-1-i)*4,9,3,color);
            }
            if(peak[c]>=1.f)p.fillRect(left+c*12,2,9,3,red);
        }
    }
};
// A MIDI-only channel has no pan, fader or audio peak. Display the
// notes actually covering the playhead, not a decorative level meter.
class MidiKeys final:public QWidget{
    static constexpr int whites=(HighestKey+1-LowestKey)/12*7;
    std::array<bool,HighestKey+1-LowestKey> active{};
public:
    explicit MidiKeys(int bus){
        setObjectName("midiKeys"+QString::number(bus));
        setAccessibleName("MIDI notes at the playhead");
        setToolTip("Notes being sent by this MIDI Out track");
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    void sync(const Song& song,int track,int tick,bool playing){
        decltype(active) current{};
        if(playing && song.rack.instruments[track].enabled && !song.value({Param::Mute,track+1},tick)){
            forEachPlacedNote(song,track,[&](const Note& n,int,int){
                if(n.pitch>=LowestKey && n.pitch<=HighestKey)current[n.pitch-LowestKey]=true;
            },tick,tick+1);
        }
        if(current!=active){
            active=current;
            setProperty("heldNotes",int(std::count(active.begin(),active.end(),true)));
            update();
        }
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        auto bounds=rect().adjusted(3,5,-4,-6);
        if(bounds.width()<36 || bounds.height()<45)return;
        p.setPen(seam);p.setBrush(floorInk);p.drawRoundedRect(bounds,4,4);
        const auto keyboard=bounds.adjusted(8,7,-8,-7);
        const auto keyY=[&](int i){return keyboard.top()+keyboard.height()*(whites-i)/whites;};
        constexpr int white[]={0,2,4,5,7,9,11};
        for(int i=0;i<whites;++i){
            const int key=i/7*12+white[i%7];
            auto r=QRect(keyboard.left(),keyY(i+1),keyboard.width(),keyY(i)-keyY(i+1)-1);
            QLinearGradient cap(r.topLeft(),r.topRight());
            const auto body=active[key]?amber:QColor("#626d7a");
            cap.setColorAt(0,body.darker(150));cap.setColorAt(.62,body.darker(108));
            cap.setColorAt(.95,body);cap.setColorAt(.975,body.lighter(124));cap.setColorAt(1,body.darker(145));
            p.fillRect(r,cap);
            if(r.height()>6)p.fillRect(r.adjusted(0,0,0,1-r.height()),QColor(255,255,255,27));
            if(i%7==0 && r.height()>=10)text(p,r.adjusted(0,0,-4,0),"C"+QString::number(i/7+LowestKey/12-1),
                active[key]?palette().color(QPalette::HighlightedText):QColor("#ffffff"),
                std::min(11,r.height()),true,Qt::AlignVCenter|Qt::AlignRight);
        }
        for(int i=0;i<whites;++i){
            if(i%7==2 || i%7==6)continue;
            const int key=i/7*12+white[i%7]+1;
            const int h=std::max(2,keyboard.height()/60);
            const QRect r(keyboard.left(),keyY(i+1)-h/2,keyboard.width()*3/5,h);
            p.fillRect(r.translated(2,1),QColor(0,0,0,90));
            p.fillRect(r,seam);
            if(h>=3){
                QLinearGradient cap(r.topLeft(),r.bottomLeft());
                const auto body=active[key]?amber:deck;
                cap.setColorAt(0,body.lighter(175));cap.setColorAt(.3,body.lighter(116));cap.setColorAt(1,body.darker(133));
                p.fillRect(r.adjusted(0,1,-2,-1),cap);
            }else if(active[key])p.fillRect(r,amber);
        }
    }
};
// These controls share the transport's real key faces. Headers and sockets
// remain normal focusable buttons for keyboard and assistive technology.
class MixerKey final:public QPushButton{
    KeyFocus keyboard;
public:
    QColor hue;
    std::function<void()> open;
    explicit MixerKey(QString title={},QColor color={}):QPushButton(title),hue(color) {
        setMinimumWidth(0);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        setFont(type(13,true));setFixedHeight(34);
    }
    bool event(QEvent* e)override{keyboard.observe(e);return QPushButton::event(e);}
    void mouseDoubleClickEvent(QMouseEvent* e)override{
        if(open && e->button()==Qt::LeftButton){setDown(false);open();e->accept();return;}
        QPushButton::mouseDoubleClickEvent(e);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        drawKeycap(p,rect(),isDown(),isChecked(),isEnabled() && underMouse(),keyboard.visible(this));
        const int offset=isDown()||isChecked()?1:0;
        const auto bounds=rect().adjusted(7,offset,-7,offset);
        const auto display=fontMetrics().elidedText(text().replace("&&","&"),Qt::ElideRight,bounds.width());
        // Resolve ink at paint time: the widget outlives a live theme preview.
        // Track colours belong to the clips, not pale lettering on pale caps.
        QColor legend=isChecked()?amber:hue.isValid()?hue:ink;
        if(deck.lightness()>127 && legend!=ink)
            legend=legend.darker(legend==amber?130:285);
        ui::text(p,bounds,display,isEnabled()?legend:low,13,true,Qt::AlignCenter);
    }
};
class Jack final:public QAbstractButton{
    KeyFocus keyboard;
    std::array<QPixmap,4> faces;
public:
    bool linked=false,source=false;
    explicit Jack(int bus,QWidget* owner):QAbstractButton(owner){
        setObjectName("mixerJack"+QString::number(bus));
        setFocusPolicy(Qt::StrongFocus);
        setContextMenuPolicy(Qt::CustomContextMenu);
        for(int i=0;i<4;i++){
            const char* names[]={"free","linked","source","down"};
            faces[i]=QPixmap(":/ayaori/mixer/jack-"+QString::fromLatin1(names[i])+".png");
        }
    }
    bool event(QEvent* e)override{keyboard.observe(e);return QAbstractButton::event(e);}
    void keyPressEvent(QKeyEvent* e)override{
        if(e->key()==Qt::Key_Enter || e->key()==Qt::Key_Return){
            if(!e->isAutoRepeat())click();
            e->accept();return;
        }
        QAbstractButton::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
        const auto c=QPoint(width()/2,height()/2);
        const int state=isDown()?3:source?2:linked?1:0;
        const auto palette=QGuiApplication::palette();
        const bool light=devices::studioLightFinish(palette);
        const char* names[]={"free","linked","source","down"};
        const auto art=light?finishedHardware(":/ayaori/mixer/jack-"+QString::fromLatin1(names[state])+".png")
                            : faces[state];
        if(!isEnabled() && !source)p.setOpacity(.43);
        if(art.isNull()){
            const auto status=source?amber:linked?(light?amber.lighter(128):sea):dim;
            p.setBrush(floorInk);p.setPen(QPen(status,2));p.drawEllipse(c,9,9);
            p.setBrush(source || linked?status:seam);p.setPen(Qt::NoPen);p.drawEllipse(c,4,4);
        }else p.drawPixmap(QRect(c-QPoint(12,12),QSize(24,24)),art);
        if(keyboard.visible(this) || (isEnabled() && underMouse())){
            p.setPen(QPen(ink,1.3));p.setBrush(Qt::NoBrush);p.drawEllipse(c,14,14);
        }
    }
};
class PatchBay final:public QWidget{
public:
    std::array<Jack*,devices::BusCount> jacks{};
    explicit PatchBay(QWidget* parent):QWidget(parent){
        setObjectName("patchBay");
        setFixedHeight(56);
        for(int i=0;i<devices::BusCount;i++)jacks[i]=new Jack(i,this);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto panel=rect().adjusted(0,0,-1,-1);
        p.setPen(seam);p.setBrush(bed);p.drawRoundedRect(panel,4,4);
        ui::line(p,3,1,width()-4,1,slab);
        const auto point=[](const Jack* jack){return QPointF(jack->x()+jack->width()/2,jack->y()+jack->height()/2);};
        auto* from=static_cast<Jack*>(nullptr);
        for(auto* jack:jacks)if(jack->source)from=jack;
        if(!from)return;
        const bool light=devices::studioLightFinish(QGuiApplication::palette());
        int n=0;
        for(auto* jack:jacks)if(jack->linked){
            auto a=point(from),b=point(jack);
            if((a.x()<0 && b.x()<0) || (a.x()>width() && b.x()>width()))continue;
            const auto depth=height()+2.-n++*6.;
            QPainterPath lead(a);lead.cubicTo(a.x(),depth,b.x(),depth,b.x(),b.y());
            QLinearGradient flow(a,b);flow.setColorAt(0,amber);
            flow.setColorAt(.74,light?amber.lighter(128):sea);
            p.setPen(QPen(QColor(0,0,0,170),5,Qt::SolidLine,Qt::RoundCap));
            p.drawPath(lead.translated(0,1.8));
            p.setPen(QPen(flow,3.8,Qt::SolidLine,Qt::RoundCap));p.drawPath(lead);
            p.setPen(QPen(QColor(255,255,255,90),.9));p.drawPath(lead.translated(0,-.8));
        }
    }
};
class Strip final:public QWidget{
    Window& w;
    int bus;
    QLabel *balanceText,*gainText,*peakText;
    MixerKey* bottom;
    QPushButton* port=nullptr;
    MidiKeys* midiKeys=nullptr;
public:
    MixerKey* header;
    ConsoleControl* fader;
    ConsoleControl* knob;
    StereoMeter* meter=new StereoMeter;
    Strip(Window& host,int index,std::function<void()> inspect,std::function<void()> reset):
            w(host),bus(index){
        setMinimumWidth(118);
        auto box=column(this,7,3);
        header=new MixerKey({},bus==devices::Master?amber:bus>devices::Master?sea:trackColor[bus]);
        header->setObjectName("bus"+QString::number(bus));
        header->setCheckable(true);header->setContextMenuPolicy(Qt::CustomContextMenu);
        box->addWidget(header);
        connect(header,&QPushButton::clicked,this,[inspect]{inspect();});
        if(bus<devices::Master){
            port=new MixerKey;
            port->setObjectName("midiChannelPort"+QString::number(bus));
            port->setToolTip("Set internal MIDI Out port");
            connect(port,&QPushButton::clicked,this,[this]{w.midiOutPort(bus);});
            box->addWidget(port);port->hide();
        }
        knob=new ConsoleControl(w,bus,true);box->addWidget(knob,1);
        balanceText=label(box,"",dim,12,false,true);balanceText->setAlignment(Qt::AlignCenter);
        balanceText->setFixedHeight(18);
        auto line=new QHBoxLayout;line->setSpacing(1);box->addLayout(line,4);
        fader=new ConsoleControl(w,bus,false);line->addWidget(fader,1);line->addWidget(meter);
        if(port){midiKeys=new MidiKeys(bus);line->addWidget(midiKeys,1);midiKeys->hide();}
        gainText=label(box,"",ink,14,true,true);gainText->setAlignment(Qt::AlignCenter);gainText->setFixedHeight(23);
        peakText=label(box,"",dim,11,false,true);peakText->setAlignment(Qt::AlignCenter);peakText->setFixedHeight(18);
        bottom=new MixerKey(bus==devices::Master?"Reset peaks":"Mute");
        bottom->setObjectName(bus==devices::Master?"resetPeaks":"mute"+QString::number(bus));
        if(bus==devices::Master){
            bottom->setAccessibleName("Reset all peak holds");
            connect(bottom,&QPushButton::clicked,this,[reset]{reset();});
        }else{
            bottom->setCheckable(true);
            if(bus<devices::Master){
                connect(bottom,&QPushButton::clicked,this,[this]{w.mute(bus);});
                w.automationMenu(bottom,{Param::Mute,bus+1});
            }else{
                const auto target=controlTarget(devices::stripKey(bus,devices::Native::Mute),true);
                w.automationMenu(bottom,target);
                connect(bottom,&QPushButton::clicked,this,[this,target]{
                    if(w.song.find(target)){w.automation(target);return;}
                    w.edit([this]{auto& g=w.song.rack.routing.groups[bus-devices::FirstBus];g.mute=!g.mute;});
                });
            }
        }
        box->addWidget(bottom);
        // Keep fader travel useful even in a 512px client.
        fader->setMinimumHeight(98);knob->setMinimumHeight(52);
    }
    void setTitle(const QString& name){
        const auto title=bus==devices::Master?"M · Master":name;
        const auto warning=w.missingTrack(bus)?QStringLiteral("Missing file or plug-in."):QString();
        const auto escaped=QString(title).replace("&","&&");
        if(header->text()==escaped && header->accessibleDescription()==warning)return;
        header->setAccessibleDescription(warning);
        header->setText(escaped);
        header->setAccessibleName("Inspect "+name);
        const auto tip=bus==devices::Master?name:bus>devices::Master?name+"\nRight-click for bus options":
            name+"\nDouble-click to open the instrument. Right-click for options.";
        header->setToolTip(Qt::convertFromPlainText(warning.isEmpty()?tip:warning+"\n"+tip));
        if(bus!=devices::Master)bottom->setAccessibleName("Mute "+name);
    }
    void sync(bool selected){
        header->hue=w.missingTrack(bus)?(deck.lightness()>127?QColor("#b1212c"):red):
            bus==devices::Master?amber:bus>devices::Master?sea:trackColor[bus];
        header->setChecked(selected);
        const int capHeight=w.prefs.touch?44:34;
        if(header->height()!=capHeight){header->setFixedHeight(capHeight);bottom->setFixedHeight(capHeight);}
        if(port){
            const auto& instrument=w.song.rack.instruments[bus];
            const bool silent=bool(instrument.midiPort);
            bottom->setChecked(w.song.value({Param::Mute,bus+1},w.tick())!=0);
            bottom->setText(w.song.find({Param::Mute,bus+1})?"Mute · Auto":"Mute");
            if(port->isHidden()==silent){
                for(auto* audio:std::array<QWidget*,6>{knob,balanceText,fader,meter,gainText,peakText})
                    audio->setVisible(!silent);
                port->setVisible(silent);midiKeys->setVisible(silent);
                meter->clear();
            }
            if(silent){
                const auto title=QString("Port %1").arg(instrument.midiPort);
                port->setFixedHeight(capHeight);
                port->setText(instrument.enabled?title:title+" · Off");
                port->setAccessibleName("MIDI Out "+port->text());
                midiKeys->sync(w.song,bus,w.tick(),w.sound.playing());
                return;
            }
        }else if(bus>devices::Master){
            const auto target=controlTarget(devices::stripKey(bus,devices::Native::Mute),true);
            const bool enabled=w.song.find(target)!=nullptr;
            bottom->setText(enabled?"Mute · Auto":"Mute");
            bottom->setChecked(enabled?w.song.value(target,w.tick())!=0:
                w.song.rack.routing.groups[bus-devices::FirstBus].mute);
        }
        knob->sync();balanceText->setText("Pan  "+knob->display());
        fader->sync();
        const bool follows=bus<devices::Master ? w.song.find({Param::Gain,bus+1}) :
            w.song.find(controlTarget(devices::stripKey(bus,devices::Native::Gain)));
        gainText->setText(fader->display());
        QColor c=follows?amber:ink;
        if(gainText->palette().color(QPalette::WindowText)!=c){
            auto palette=gainText->palette();palette.setColor(QPalette::WindowText,c);gainText->setPalette(palette);
        }
        for(int i=0;i<2;++i){
            float next=w.sound.monitor.peak[bus*2+i].exchange(0)*.00001f;
            meter->now[i]=std::max(next,meter->now[i]*.85f);
            meter->peak[i]=std::max(next,meter->peak[i]);
        }
        auto top=std::max(meter->peak[0],meter->peak[1]);
        peakText->setText(follows?"Automation":"Peak  "+levelText(top));
        meter->update();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);auto r=rect().adjusted(0,0,-1,-1);
        QLinearGradient metal(0,0,width(),0);
        metal.setColorAt(0,slab.lighter(105));metal.setColorAt(.07,slab.darker(108));
        metal.setColorAt(.77,deck.lighter(105));metal.setColorAt(.97,deck.darker(103));
        metal.setColorAt(1,bed);
        p.setPen(seam);p.setBrush(metal);p.drawRoundedRect(r,4,4);
        ui::line(p,3,1,r.right()-3,1,QColor("#515760"));
        const int lip=header->geometry().bottom()+3;
        ui::line(p,10,lip,r.right()-10,lip,QColor("#1a1e23"));
    }
};
}
struct Mixer::Surface final:QWidget{
    Window& w;
    static constexpr int Master=devices::Master,First=devices::FirstBus,Count=devices::BusCount;
    std::array<Strip*,Count> strips{};
    QScrollArea *trackViewport,*pins;
    QHBoxLayout *channelsRow,*bank,*docked;
    int visibleTracks=-1,pinned=-1;
    QWidget *console,*right,*analysis,*midi,*section;
    PatchBay* patch;
    Analyzer *analyzer,*masterScope;
    devices::DeviceRack* rack;
    Button *back,*backFromRack;
    MixerKey *addBus,*route,*plug,*fxButton;
    QLabel *fxTitle,*receivers;
    QComboBox* choice;
    QCheckBox *hold,*midiPower;
    QSpinBox* port;
    int focus=Master;
    bool detail=false,showSpectrum=false,resizePending=false;
    bool isMidi(int channel)const{
        return channel>=0 && channel<Master && w.song.rack.instruments[channel].midiPort;
    }
    bool isPinned(int i)const{
        return i>=First && i<Count && w.song.rack.routing.groups[i-First].pinned;
    }
    explicit Surface(Window& window):w(window){
        auto board=row(this,7,7);
        console=new QWidget;
        auto left=column(console,0,4);
        auto* commands=new QHBoxLayout;commands->setContentsMargins(0,0,0,0);commands->setSpacing(6);
        left->addLayout(commands);
        addBus=new MixerKey("+  Bus");addBus->setObjectName("addMixerBus");
        addBus->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);addBus->setFixedWidth(86);addBus->setToolTip("Add an audio bus");
        commands->addWidget(addBus);
        connect(addBus,&QPushButton::clicked,this,[this]{nameBus(-1);});
        route=new MixerKey;route->setObjectName("mixerRoute");
        route->setMaximumWidth(408);commands->addWidget(route,1);commands->addStretch(0);
        connect(route,&QPushButton::clicked,this,[this]{routingMenu(route->mapToGlobal(QPoint(0,route->height())));});
        // Only the channel banks scroll. The Master never leaves the left rail.
        channelsRow=new QHBoxLayout;channelsRow->setSpacing(4);left->addLayout(channelsRow,1);
        patch=new PatchBay(console);left->addWidget(patch);
        const auto viewport=[this](QString id,QHBoxLayout*& fill){
            auto* area=new QScrollArea;area->setObjectName(id);area->setFrameShape(QFrame::NoFrame);
            area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            area->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            area->setWidgetResizable(true);area->setFocusPolicy(Qt::NoFocus);
            auto* inner=new QWidget;fill=row(inner,0,3);area->setWidget(inner);
            connect(area->horizontalScrollBar(),&QScrollBar::valueChanged,this,[this]{patchCables();});
            inner->installEventFilter(this);area->viewport()->installEventFilter(this);
            return area;
        };
        trackViewport=viewport("mixerBank",bank);pins=viewport("mixerDock",docked);
        for(int i=0;i<Count;i++){
            auto* s=new Strip(w,i,[this,i]{select(i);},[this]{clearPeaks();});
            strips[i]=s;
            if(i!=Master)bank->addWidget(s,1);
            s->installEventFilter(this);
            auto* head=s->header;
            if(i!=Master){
                head->open=[this,i]{if(i<Master)w.mixer->openSource(i);else nameBus(i);};
                connect(head,&QPushButton::customContextMenuRequested,this,[this,i,head](QPoint p){
                    channelMenu(i,head->mapToGlobal(p));
                });
            }
            auto* jack=patch->jacks[i];
            connect(jack,&QAbstractButton::clicked,this,[this,i]{
                if(i<Master || focus==Master || isMidi(focus))select(i);else output(focus,i,false);
            });
            connect(jack,&QWidget::customContextMenuRequested,this,[this,i,jack](QPoint p){
                if(i<Master)select(i);
                routingMenu(jack->mapToGlobal(p),i<Master?-1:i);
            });
        }
        channelsRow->addWidget(strips[Master]);
        channelsRow->addWidget(pins);
        channelsRow->addWidget(trackViewport,1);
        channelsRow->addStretch(0);
        board->addWidget(console,1);
        right=new QWidget;right->setMinimumWidth(324);
        auto stack=column(right,0,4);
        section=new QWidget;auto info=row(section,0,4);stack->addWidget(section);
        fxTitle=label(info,"",ink,14,true);
        fxTitle->setObjectName("fxChannelTitle");fxTitle->setTextFormat(Qt::PlainText);
        fxTitle->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        info->setStretch(0,1);
        plug=new MixerKey("+ Plug-in…");plug->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);plug->setFixedWidth(108);plug->setObjectName("mixerAddPlugin");
        info->addWidget(plug);
        connect(plug,&QPushButton::clicked,this,[this]{
            if(!isMidi(focus))w.picker(true,focus);
        });
        fxButton=new MixerKey("VST3…");fxButton->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);fxButton->setFixedWidth(82);fxButton->setObjectName("vstMixer");
        info->addWidget(fxButton);
        connect(fxButton,&QPushButton::clicked,this,[this]{externalMenu();});
        const auto channels=[this]{detail=false;fit();};
        backFromRack=new Button(G::Back,"Channels");backFromRack->setObjectName("backToChannels");
        info->addWidget(backFromRack);
        connect(backFromRack,&QToolButton::clicked,this,channels);
        midi=new QWidget;auto midiBox=column(midi,12,10);stack->addWidget(midi,1);
        midiPower=new QCheckBox("Send MIDI");midiPower->setObjectName("midiOutPower");midiBox->addWidget(midiPower);
        connect(midiPower,&QCheckBox::clicked,this,[this](bool on){
            if(isMidi(focus))w.edit([&]{w.song.rack.instruments[focus].enabled=on;});
        });
        label(midiBox,"Port",dim,12,true);
        port=new QSpinBox;port->setObjectName("midiOutPort");port->setAccessibleName("MIDI Out port");
        port->setRange(1,devices::MaxMidiPort);port->setMinimumHeight(36);midiBox->addWidget(port);
        connect(port,&QSpinBox::valueChanged,this,[this](int value){
            if(isMidi(focus))w.edit([&]{w.song.rack.instruments[focus].midiPort=value;});
        });
        receivers=label(midiBox,"",dim,13);receivers->setObjectName("midiDestinations");
        receivers->setTextFormat(Qt::PlainText);receivers->setWordWrap(true);midiBox->addStretch();
        rack=new devices::DeviceRack;
        rack->setMinimumHeight(298);
        stack->addWidget(rack,1);
        masterScope=new Analyzer;masterScope->setObjectName("emptyMasterMonitor");
        rack->setChainMonitor(masterScope);
        rack->setInsertOpener([this](int target,int id){w.editEffect(target,id);});
        rack->setInstalledEffects([this](QMenu* menu,int bus,int anchor,bool replace,int position){
            if(isMidi(bus))return;
            // Only chain-compatible FX, never instruments, factory presets
            // or an uninstalled legacy Neptunia. Capture a value: a rescan
            // can replace every library entry while the menu is visible.
            for(int i=0;i<w.library->rowCount();++i){
                const auto* entry=w.library->entry(i);
                if(!entry || entry->role!=Role::Effect || entry->device!=Device::Ayplug ||
                   !pluginEntry(*entry))continue;
                auto* item=menu->addAction(QString(entry->name).replace("&","&&"));
                item->setObjectName("insert_"+entry->ayId);
                item->setToolTip(Qt::convertFromPlainText(entry->location));
                connect(item,&QAction::triggered,this,[this,bus,anchor,replace,position,e=*entry]{
                    if(focus!=bus || !channelVisible(w.song,bus) || isMidi(bus))return;
                    w.ay->attachEffect(e,bus,anchor,replace,position);
                });
            }
            // VST3 has its own pre-rack operator in this engine. Never lie
            // about insertion order, or let Replace destroy another slot.
            if(!anchor && !replace && bus<Master && !w.song.tracks[bus].ay.binding){
                auto* vst=menu->addAction("VST3 · Before slots…");
                vst->setObjectName("chooseExternalVstFx");
                connect(vst,&QAction::triggered,this,[this,bus]{
                    if(focus==bus && channelVisible(w.song,bus) && !isMidi(bus))w.picker(true,bus,0,false,true);
                });
            }
            auto* folders=menu->addAction("Plug-in folders…");
            folders->setObjectName("effectFolders");
            connect(folders,&QAction::triggered,this,[this]{w.settings(SettingsPage::Plugins);});
            menu->addSeparator();
        });
        rack->setSlotCapture([this](int target,int id,bool bypass,int amount)->std::function<void()>{
            for(auto* editor:std::as_const(w.effectEditors))
                if(editor->matches(target,id))return editor->captureSlot(bypass,amount);
            return {};
        });
        rack->setSlotMenu([this](int target,int id,bool power,QPoint at,std::function<void()> exact){
            if(const auto* slot=w.song.rack.bus[target].find(id)){
                auto key=devices::insertKey(target,*slot,power?devices::Native::Bypass:devices::Native::Mix);
                if(auto info=w.song.control(key)){
                    w.showAutomationMenu(at,controlTarget(key,info->steps>0),std::move(exact));
                    return true;
                }
            }
            return false;
        });
        rack->setSession(&w.history,[this]{w.publish();});rack->setSampleRate(Rate);
        rack->selectBus(focus);
        rack->setPreview([this]{if(w.sound.playing())w.sound.publish(w.compileLive(w.song));});
        auto scope=new Button(G::Spectrum,"Spectrum and waveform");scope->setObjectName("showAnalysis");
        rack->addHeaderControl(scope);
        connect(scope,&QToolButton::clicked,this,[this]{showSpectrum=true;fit();sync();});
        analysis=new QWidget;
        stack->addWidget(analysis,1);
        auto content=column(analysis,8,8);
        auto header=new QHBoxLayout;header->setSpacing(6);content->addLayout(header);
        back=button(header,G::Back,"Channels",channels);
        button(header,G::Mixer,"Effect slots",[this]{showSpectrum=false;fit();sync();})
            ->setObjectName("showRack");
        choice=new Selector;choice->setObjectName("monitorBus");choice->setAccessibleName("Monitor source");
        choice->setMinimumContentsLength(5);
        choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        header->addWidget(choice,1);
        connect(choice,&QComboBox::activated,this,[this](int row){select(choice->itemData(row).toInt());});
        auto windowSize=new Selector;
        for(int n:{1024,2048,4096})windowSize->addItem(QString::number(n)+" samples",n);
        windowSize->setCurrentIndex(1);windowSize->setAccessibleName("Waveform length");header->addWidget(windowSize);
        hold=new QCheckBox("Hold");hold->setObjectName("holdAnalyzer");header->addWidget(hold);
        analyzer=new Analyzer;content->addWidget(analyzer,1);
        connect(windowSize,&QComboBox::activated,this,[this,windowSize](int){
            analyzer->scopeFrames=windowSize->currentData().toInt();analyzer->update();
        });
        connect(hold,&QCheckBox::toggled,this,[this](bool on){analyzer->hold=on;});
        board->addWidget(right);
        analysis->hide();
        updateChannels();
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    }
    void clearPeaks(){
        for(auto& p:w.sound.monitor.peak)p.store(0);
        for(auto s:strips)s->meter->clear();
        sync();
    }
    QMenu* menu(QString name){
        auto* m=new QMenu(this);m->setObjectName(name);m->setAttribute(Qt::WA_DeleteOnClose);return m;
    }
    void externalMenu(){
        const int t=focus;
        if(t<0 || t>=Master || !w.song.tracks[t].externalFx.source.binding)return;
        auto* m=menu("mixerExternalFx");
        const auto& fx=w.song.tracks[t].externalFx;
        auto* edit=m->addAction("Parameters / automation…",[this,t]{editVstEffect(w,t);});
        edit->setObjectName("vstFxParameters");
        edit->setEnabled(!w.vstFxSlots[t].selectedBundle.isEmpty());
        m->addAction(QString("Mix %1%…").arg(fx.mix),[this,t]{
            bool ok=false;
            auto value=QInputDialog::getInt(this,"VST3 effect","Mix (%)",w.song.tracks[t].externalFx.mix,0,100,1,&ok);
            if(ok)w.edit([&]{w.song.tracks[t].externalFx.mix=value;});
        });
        m->addAction(fx.bypass?"Enable effect":"Bypass effect",[this,t]{
            w.edit([&]{auto& item=w.song.tracks[t].externalFx;item.bypass=!item.bypass;});
        });
        m->addAction("Relink effect…",[this,t]{w.chooseVstFx(t);});
        m->addAction("Detach effect",[this,t]{w.edit([&]{w.song.tracks[t].externalFx={};});});
        m->popup(fxButton->mapToGlobal(QPoint(0,fxButton->height())));
    }
    int freeBus()const{
        for(int i=First;i<Count;i++)if(!channelVisible(w.song,i))return i;
        return -1;
    }
    void nameBus(int id){
        const bool adding=id<0;
        if(adding)id=freeBus();
        if(id<First || id>=Count)return;
        const auto label=adding?QString("Bus %1").arg(id-First+1):channelName(w.song,id);
        bool ok=false;
        const auto name=trackLabel(QInputDialog::getText(this,adding?"Add bus":"Rename bus","Name",
                                                        QLineEdit::Normal,label,&ok));
        if(!ok || name.isEmpty())return;
        w.edit([&]{w.song.rack.routing.groups[id-First].name=name.toStdString();});
        select(id);
    }
    void channelMenu(int t,QPoint point){
        if(!channelVisible(w.song,t) || t==Master)return;
        auto* m=menu("mixerChannelMenu");
        if(t<Master){
            const bool clip=w.song.tracks[t].isAudio();
            m->addAction(w.song.tracks[t].emptyAudio?"Add audio clip…":clip?"Edit audio clip…":"Open instrument…",[this,t]{w.mixer->openSource(t);})
                ->setObjectName("mixerOpenInstrument"+QString::number(t));
            if(!clip)m->addAction("Replace instrument…",[this,t]{w.picker(false,t);})
                ->setObjectName("mixerReplaceInstrument"+QString::number(t));
            if(w.song.tracks[t].external.binding)m->addAction("Relink instrument…",[this,t]{w.chooseVst(t);});
        }else{
            m->addAction("Rename bus…",[this,t]{nameBus(t);})->setObjectName("renameMixerBus");
            m->addAction(isPinned(t)?"Unpin bus":"Pin next to Master",[this,t]{
                w.edit([&]{auto& g=w.song.rack.routing.groups[t-First];g.pinned=!g.pinned;});
                select(t);
            })->setObjectName("pinMixerBus");
            m->addSeparator();
            m->addAction("Remove bus…",[this,t]{
                if(QMessageBox::question(this,"Remove bus",
                     "Remove this bus and its effects? Tracks routed only here will become silent. Undo restores the connections.",
                     QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Yes)
                    w.edit([&]{w.song.rack.removeBus(t);});
            })->setObjectName("removeMixerBus");
        }
        m->popup(point);
    }
    bool canConnect(int source,int dest)const{
        if(source==Master || isMidi(source) || source==dest || dest<Master ||
           !channelVisible(w.song,source) || !channelVisible(w.song,dest))return false;
        auto candidate=w.song.rack.routing;
        return candidate.connect(source,dest);
    }
    void output(int source,int dest,bool only){
        if(!canConnect(source,dest))return;
        w.edit([&]{w.song.rack.routing.connect(source,dest,only);});
    }
    void routingMenu(QPoint position,int single=-1){
        const int source=focus;
        if(source==Master || isMidi(source))return;
        auto* m=menu("mixerRouting");
        for(int i=Master;i<Count;i++){
            if(!channelVisible(w.song,i) || (single>=Master && i!=single) || source==i)continue;
            const auto name=channelName(w.song,i).replace("&","&&");
            const bool ok=canConnect(source,i),linked=w.song.rack.routing.feeds(source,i);
            if(!m->actions().isEmpty())m->addSeparator();
            auto* action=m->addAction((linked?"Disconnect from ":"Send to ")+name,[this,source,i]{output(source,i,false);});
            action->setObjectName("mixerSend"+QString::number(i));action->setEnabled(ok);
            auto* only=m->addAction(single>=Master?"Route to this bus only":"Route only to "+name,
                                    [this,source,i]{output(source,i,true);});
            only->setObjectName("mixerOnly"+QString::number(i));
            only->setEnabled(ok && w.song.rack.routing.outputs[source]!=devices::Routing::bit(i));
        }
        if(m->actions().isEmpty()){m->deleteLater();return;}
        m->popup(position);
    }
    void syncMidi(){
        const auto& send=w.song.rack.instruments[focus];
        QSignalBlocker block(port);port->setValue(send.midiPort);
        midiPower->setChecked(send.enabled);
        QStringList names;
        for(int t=0;t<Count;t++){
            if(!channelVisible(w.song,t) || isMidi(t))continue;
            const auto& chain=w.song.rack.bus[t];
            for(int j=0;j<chain.count;j++){
                const auto* voice=std::get_if<devices::Neptunia>(&chain.entries[j].settings);
                if(voice && voice->enabled && voice->port==send.midiPort)
                    names<<QString("%1 · Neptunia %2").arg(channelName(w.song,t)).arg(chain.row(j)+1);
            }
        }
        receivers->setText(!send.enabled?"MIDI Out is off.":names.isEmpty()?"No receiver on this port.":names.join("\n"));
    }
    void revealSelection(){
        if(focus==Master || !channelVisible(w.song,focus))return;
        auto* area=isPinned(focus)?pins:trackViewport;
        if(!area->isVisible())return;
        area->widget()->layout()->activate();
        area->ensureWidgetVisible(strips[focus],0,0);
    }
    void alignBanks(){
        // If a bank needs a horizontal scrollbar, the mark for 0 dB must
        // still line up with that on the fixed Master and pinned channels.
        const auto height=[](const QScrollArea* area){
            return area->isVisible() && area->horizontalScrollBar()->isVisible()?
                area->horizontalScrollBar()->height():0;
        };
        const int pinnedBar=height(pins),bankBar=height(trackViewport);
        const int tallest=std::max(pinnedBar,bankBar);
        for(int i=0;i<Count;i++)if(strips[i]->isVisible()){
            auto* box=strips[i]->layout();
            const int pad=tallest-(i==Master?0:isPinned(i)?pinnedBar:bankBar);
            if(box->contentsMargins().bottom()!=7+pad)box->setContentsMargins(7,7,7,7+pad);
        }
    }
    bool eventFilter(QObject* target,QEvent* ev)override{
        const auto type=ev->type();
        if(strips.back() && !resizePending && (type==QEvent::Resize || type==QEvent::Show || type==QEvent::Hide) &&
           (target==trackViewport->viewport() || target==pins->viewport())){
            // Wait for Qt to negotiate the scrollbar before aligning the
            // socket and fader hit targets. Manual scrolling never snaps back.
            resizePending=true;
            QTimer::singleShot(0,this,[this]{
                resizePending=false;
                if(!isVisible())return;
                alignBanks();revealSelection();patchCables();
            });
        }
        if(type==QEvent::Resize || type==QEvent::Move || type==QEvent::Show){
            if(strips.back() && patch)patchCables();
        }
        return QWidget::eventFilter(target,ev);
    }
    void patchCables(){
        if(!isVisible() || !console->isVisible())return;
        const bool audio=focus!=Master && !isMidi(focus);
        const int size=w.prefs.touch?44:32;
        // Remap socket positions after each bank scroll. Clip to its own
        // viewport: a hidden destination should never cover Master's jack.
        for(int i=0;i<Count;i++){
            auto* jack=patch->jacks[i];
            auto* strip=strips[i];
            jack->source=audio && i==focus;
            jack->linked=audio && w.song.rack.routing.feeds(focus,i);
            if(!channelVisible(w.song,i) || !strip->isVisible() || isMidi(i)){
                jack->hide();jack->move(-size,0);continue;
            }
            const auto x=strip->mapTo(console,QPoint(strip->width()/2,0)).x();
            const auto* viewport=i==Master?strip->parentWidget():(isPinned(i)?pins:trackViewport)->viewport();
            const auto edge=viewport->mapTo(console,QPoint()).x();
            const bool onScreen=x-size/2>=edge && x+size/2<=edge+viewport->width();
            const int pos=onScreen?x:x<edge?-size:patch->width()+size;
            jack->setGeometry(pos-size/2,1,size,size);
            jack->setVisible(onScreen);
            if(!onScreen)continue;
            const bool target=audio && i>=Master && i!=focus;
            const bool allowed=!target || canConnect(focus,i);
            jack->setEnabled(allowed);
            const auto name=channelName(w.song,i);
            const auto tip=!allowed?"Feedback prevented: "+name:
                target?(jack->linked?"Disconnect from ":"Send to ")+name+"\nRight-click to route only here.":
                jack->source?"Output of "+name:"Select "+name;
            jack->setAccessibleName(tip);jack->setToolTip(Qt::convertFromPlainText(tip));
            jack->update();
        }
        patch->update();
    }
    void syncLabels(){
        const auto name=channelName(w.song,focus);
        const auto title=name+(isMidi(focus)?" · MIDI Out":" · FX");
        fxTitle->setText(fxTitle->fontMetrics().elidedText(title,Qt::ElideRight,std::max(80,fxTitle->width())));
        const auto source=sourceLabel(w.song,focus);
        const auto description=source.isEmpty()?title:title+"\nSource: "+source;
        fxTitle->setAccessibleName(title);fxTitle->setAccessibleDescription(source);
        fxTitle->setToolTip(Qt::convertFromPlainText(description));
        const int available=freeBus();
        addBus->setEnabled(available>=0);
        addBus->setToolTip(available>=0?"Add an audio bus":"All four buses are in use");
        const bool audio=focus!=Master && !isMidi(focus);
        QStringList dest;
        for(int i=Master;i<Count;i++)if(w.song.rack.routing.feeds(focus,i))dest<<channelName(w.song,i);
        const auto text=focus==Master?QString("Main output"):isMidi(focus)?
            QString("MIDI · Port %1").arg(w.song.rack.instruments[focus].midiPort):
            dest.isEmpty()?QString("No output"):QString("→ ")+dest.join(" + ");
        route->setEnabled(audio);
        route->setText(QString(text).replace("&","&&"));
        route->setAccessibleName(name+": "+text);
        route->setToolTip(Qt::convertFromPlainText(name+": "+text+(audio?"\nSelect an output or click a socket.":"")));
        route->hue=audio && dest.isEmpty()?red:QColor{};
        patchCables();
    }
    void updateChannels(){
        int row=0,numberPinned=0;
        bool layoutChanged=false;
        for(int i=0;i<Count;++i){
            auto* strip=strips[i];
            const bool active=channelVisible(w.song,i);
            if(i>=First){
                const bool fixed=isPinned(i);
                if(fixed)numberPinned++;
                if((docked->indexOf(strip)>=0)!=fixed){
                    auto* from=fixed?bank:docked;
                    auto* to=fixed?docked:bank;
                    from->removeWidget(strip);
                    int at=0;
                    for(int t=0;t<i;t++)if(to->indexOf(strips[t])>=0)++at;
                    to->insertWidget(at,strip,1);
                    // Reparenting temporarily hides a widget until Qt's
                    // queued show. Explicitly suppress that show on removal.
                    strip->setVisible(active);
                    layoutChanged=true;
                }
            }
            if(strip->isHidden()==active){strip->setVisible(active);layoutChanged=true;}
            if(!active)continue;
            const auto title=channelName(w.song,i);
            strip->setTitle(title);
            if(row>=choice->count())choice->addItem(title,i);
            else if(choice->itemData(row).toInt()!=i || choice->itemText(row)!=title){
                choice->setItemText(row,title);choice->setItemData(row,i);
            }
            ++row;
        }
        while(choice->count()>row)choice->removeItem(choice->count()-1);
        if(!channelVisible(w.song,focus)){
            focus=Master;
            rack->selectBus(focus);analyzer->select(focus);masterScope->select(focus);
            hold->setChecked(analyzer->hold);
            w.sound.monitor.focus.store(isVisible()?focus:-1);
        }
        if(choice->currentData().toInt()!=focus)choice->setCurrentIndex(choice->findData(focus));
        const int tracks=row-1-numberPinned;
        if(layoutChanged || tracks!=visibleTracks || pinned!=numberPinned){
            visibleTracks=tracks;pinned=numberPinned;
            trackViewport->widget()->setMinimumWidth(std::max(0,tracks*121-3));
            pins->widget()->setMinimumWidth(std::max(0,pinned*121-3));
        }
        fit();
        if(isMidi(focus))syncMidi();
        syncLabels();
    }
    void select(int i){
        if(!channelVisible(w.song,i))return;
        if(isMidi(i))showSpectrum=false;
        focus=i;detail=true;choice->setCurrentIndex(choice->findData(i));
        if(i<Master && w.mode==View::Mixer && w.track!=i){
            w.select(i,w.slot);
            w.arrange->reveal(i);
        }
        rack->selectBus(i);
        analyzer->select(i);masterScope->select(i);hold->setChecked(analyzer->hold);
        w.sound.monitor.focus.store(isVisible()?i:-1);sync();
        w.ay->syncCaptureSource();
        revealSelection();
        patchCables();
        w.browser->catalog->sync();
    }
    void fit(){
        const bool groups=visibleTracks>0 || pinned>0;
        const bool small=width()<965 && groups;
        const bool midiOnly=isMidi(focus);
        const bool analyzerOn=showSpectrum && !midiOnly;
        back->setVisible(small);
        backFromRack->setVisible(small);
        rack->setVisible(!analyzerOn && !midiOnly);
        midi->setVisible(midiOnly);analysis->setVisible(analyzerOn);
        section->setVisible(!analyzerOn);
        const bool track=focus<Master && !midiOnly;
        const bool external=track && w.song.tracks[focus].externalFx.source.binding;
        rack->setTouchRows(w.prefs.touch);
        plug->setVisible(!midiOnly);
        plug->setToolTip("Search installed effect plug-ins");
        fxButton->setVisible(external);
        if(external)fxButton->setToolTip(w.song.tracks[focus].externalFx.bypass?"VST3 · Bypassed":"VST3 effect options");
        const int cap=w.prefs.touch?44:34;
        section->setFixedHeight(cap);
        for(auto* key:{addBus,route,plug,fxButton})key->setFixedHeight(cap);
        patch->setFixedHeight(w.prefs.touch?60:53);
        const bool inspector=!small || detail;
        const int widthHint=analyzerOn?408:352;
        const int room=width()-14-(inspector?widthHint+7:0);
        // Keep Master and the bank side by side even in compact mode
        // whenever at least one full additional strip can be shown.
        const bool bankFits=room>=244;
        const bool pinFits=bankFits && (room>=366 || !visibleTracks || isPinned(focus));
        const bool showDock=pinned>0 && pinFits;
        const bool showBank=visibleTracks>0 && bankFits && (room>=366 || !showDock);
        trackViewport->setVisible(showBank);
        trackViewport->setMaximumWidth(std::max(118,visibleTracks*169));
        channelsRow->setStretch(3,showBank?0:1);
        pins->setVisible(showDock);
        strips[Master]->setFixedWidth(std::clamp(room/4,118,144));
        if(showDock)pins->setFixedWidth(std::min(pinned*127,std::max(118,room-strips[Master]->width()-10-(showBank?118:0))));
        // The narrow rack stays at the right edge, even with no tracks.
        console->setVisible(room>=118 || !inspector);
        right->setFixedWidth(std::min(widthHint,std::max(324,width()-14)));right->setVisible(inspector);
    }
    void sync(){
        updateChannels();
        auto& m=w.sound.monitor;
        m.drain([this](auto& packet){
            analyzer->feed(packet);
            if(masterScope->isVisible())masterScope->feed(packet);
        });
        for(int i=0;i<Count;++i)
            if(!strips[i]->isHidden())strips[i]->sync(i==focus);
        auto peaks=w.sound.meters();
        if(!w.effectEditors.isEmpty())w.feedEffects(peaks);
        if(!right->isVisible() || isMidi(focus))return;
        if(showSpectrum)analyzer->refresh();
        else{
            rack->setPlayhead(w.tick());
            rack->setMeters(peaks);
            rack->refresh();
            if(masterScope->isVisible())masterScope->refresh();
        }
    }
    void resizeEvent(QResizeEvent*)override{fit();syncLabels();}
    void paintEvent(QPaintEvent*)override{QPainter p(this);p.fillRect(rect(),floorInk);}
};
void Mixer::openSource(int t){
    if(t<0 || t>=devices::Master || !channelVisible(w.song,t))return;
    const auto& tr=w.song.tracks[t];
    const auto& inst=w.song.rack.instruments[t];
    if(tr.emptyAudio){importAudio(w,w.tick(),{},t);return;}
    if(tr.sample.region){editAudioClip(w,t);return;}
    if(inst.midiPort){w.midiOutPort(t);return;}
    if(tr.ay.binding){w.ay->open(t);return;}
    if(tr.external.binding){w.editVst(t);return;}
    if(inst.kinu){w.editKinu(t);return;}
    // A legacy oscillator, drum map or WAV is still a valid source. Show
    // the real source and an audition row, never an empty SoundFont editor.
    auto* editor=new QDialog(&w);
    editor->setAttribute(Qt::WA_DeleteOnClose);editor->setObjectName("trackSource");
    editor->setWindowTitle(channelName(w.song,t)+" · Instrument");
    auto* box=column(editor,14,9);
    const bool drums=drumMap(w.song,t);
    const auto description=inst.font?QString::fromStdString(inst.font->name()):sourceLabel(w.song,t);
    label(box,description,ink,16,true)->setTextFormat(Qt::PlainText);
    if(inst.font){
        auto* pick=new Selector;pick->setObjectName("sourcePreset");pick->setAccessibleName("SoundFont preset");
        for(const auto& patch:inst.font->presets()){
            pick->addItem(QString::fromStdString(patch.name));
            if(patch.bank==inst.bank && patch.program==inst.program)pick->setCurrentIndex(pick->count()-1);
        }
        auto* level=new QDoubleSpinBox;level->setObjectName("sourceLevel");level->setAccessibleName("SoundFont level");
        level->setRange(-60,6);level->setDecimals(1);level->setSingleStep(.5);level->setSuffix(" dB");
        level->setValue(inst.levelDb10/10.);
        if(!inst.enabled){
            auto* enable=new MixerKey("Enable SoundFont");box->addWidget(enable);
            connect(enable,&QPushButton::clicked,editor,[this,t,enable]{
                w.edit([&]{w.song.rack.instruments[t].enabled=true;});enable->hide();
            });
        }
        box->addWidget(pick);box->addWidget(level);
        w.controlMenu(level,ControlKey::make(t,DeviceKind::SoundFont,uint32_t(devices::Native::Level)));
        connect(pick,&QComboBox::activated,editor,[this,t](int index){
            auto& target=w.song.rack.instruments[t];
            if(!target.font || index<0 || size_t(index)>=target.font->presets().size())return;
            w.edit([&]{const auto& patch=target.font->presets()[index];target.bank=patch.bank;target.program=patch.program;});
        });
        connect(level,&QDoubleSpinBox::valueChanged,editor,[this,t](double value){
            w.edit([&]{w.song.rack.instruments[t].levelDb10=int(std::lround(10*value));});
        });
    }
    auto* pads=new QHBoxLayout;box->addLayout(pads);
    const std::array<int,3> notes=drums?std::array{36,38,42}:std::array{48,60,67};
    for(auto key:notes){
        const auto text=drums?(key==36?"Kick":key==38?"Snare":"Hat"):noteName(key);
        auto* pad=new MixerKey(text);pad->setObjectName("audition"+QString::number(key));
        pad->setMinimumWidth(84);pad->setFixedHeight(44);pads->addWidget(pad);
        connect(pad,&QPushButton::clicked,editor,[this,t,key]{
            if(!w.sound.audition(w.song,t,key,100))w.status->setText("No compatible output for preview.");
        });
    }
    editor->resize(362,editor->sizeHint().height());editor->open();
}
Mixer::Mixer(Window& w):Pane(w){
    surface=new Surface(w);
    column(this)->addWidget(surface);
    setMinimumWidth(548);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
}
void Mixer::inspect(int bus,int insert){
    surface->showSpectrum=false;
    surface->select(bus);
    if(insert)surface->rack->selectInsert(insert);
    w.ay->syncCaptureSource();
    surface->fit();surface->sync();
}
void Mixer::sync(){surface->sync();}
void Mixer::reset(){
    surface->showSpectrum=false;
    surface->focus=devices::Master;
    surface->detail=false;
    w.sound.monitor.focus.store(isVisible()?devices::Master:-1);
    surface->rack->selectBus(devices::Master);
    surface->analyzer->select(devices::Master);
    surface->masterScope->select(devices::Master);
    surface->masterScope->reset();
    surface->updateChannels();
    surface->rack->setSession(&w.history,[this]{w.publish();});
    surface->fit();
    surface->analyzer->reset();surface->hold->setChecked(false);
    (void)w.sound.meters();
    w.sound.monitor.drain([](auto&){});
    for(auto& p:w.sound.monitor.peak)p.store(0);
    for(auto s:surface->strips)s->meter->clear();
}
bool Mixer::cancelGesture(){
    if(surface->rack->cancelGesture())return true;
    for(auto s:surface->strips)if(s->fader->cancel() || (s->knob && s->knob->cancel()))return true;
    return false;
}
int Mixer::selectedBus()const{return surface->focus;}
int Mixer::selectedInsert()const{return surface->rack->selectedInsert();}
float Mixer::peak(int bus,int channel)const{return surface->strips[bus]->meter->peak[channel];}
void Mixer::resizeEvent(QResizeEvent*){surface->fit();}
void Mixer::showEvent(QShowEvent*){surface->detail=false;surface->fit();w.sound.monitor.focus.store(surface->focus);surface->sync();}
void Mixer::hideEvent(QHideEvent*){w.sound.monitor.focus.store(-1);}
}
