// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
#include "ay_host.hpp"
#include "channels.hpp"
#include <QScrollArea>
#include <QTextDocument>
#include <QInputDialog>
#include "browser.hpp"
#include "catalog_view.hpp"
#include "console.hpp"
#include "analyzer.hpp"
#include "src/devices/ui/device_rack.hpp"
#include <QCheckBox>
#include <QPushButton>
#include <QResizeEvent>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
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
        for(int c=0;c<2;++c){
            int count=led(now[c]),maximum=led(peak[c]);
            for(int i=0;i<n;++i){
                bool hot=i>=n-1,warm=i>=n*9/10;
                QColor color=hot?red:warm?amber:sea;
                if(i==maximum-1)color=peak[c]>=1.f?red:ink;
                else if(i>=count)color=QColor("#232a2e");
                p.fillRect(left+c*12,top+(n-1-i)*4,9,3,color);
            }
            if(peak[c]>=1.f)p.fillRect(left+c*12,2,9,3,red);
        }
    }
};
class MasterReadout final:public QWidget{
    StereoMeter& meter;
public:
    explicit MasterReadout(StereoMeter& tap):meter(tap){
        setMinimumHeight(61);setMaximumHeight(116);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        auto screen=rect().adjusted(3,3,-4,-4);
        p.setPen(seam);p.setBrush(floorInk);p.drawRoundedRect(screen,4,4);
        int y=height()/2;
        for(int i=0;i<2;++i){
            auto r=QRect(11,y-19+i*19,width()-22,19);
            text(p,r,i?"R":"L",dim,11,true);
            text(p,r,levelText(meter.peak[i]),meter.peak[i]>=1?red:amber,14,true,Qt::AlignRight|Qt::AlignVCenter,true);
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
                active[key]?seam:ink,std::min(11,r.height()),true,Qt::AlignVCenter|Qt::AlignRight);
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
class Strip final:public QWidget{
    Window& w;
    int bus;
    QString title;
    QPushButton* header;
    void fitTitle(){
        const auto text=header->fontMetrics().elidedText(title,Qt::ElideRight,std::max(40,width()-48));
        header->setText(QString(text).replace("&","&&"));
    }
    void resizeEvent(QResizeEvent*)override{fitTitle();}
    QLabel *balanceText=nullptr,*gainText,*peakText;
    MasterReadout* master=nullptr;
    QPushButton* bottom;
    QPushButton* port=nullptr;
    MidiKeys* midiKeys=nullptr;
public:
    ConsoleControl* fader;
    ConsoleControl* knob=nullptr;
    StereoMeter* meter=new StereoMeter;
    Strip(Window& host,int index,std::function<void()> inspect,std::function<void()> reset):
            w(host),bus(index){
        setMinimumWidth(136);
        auto box=column(this,10,5);
        header=new QPushButton;header->setObjectName("bus"+QString::number(bus));
        header->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        header->setCheckable(true);header->setFixedHeight(34);box->addWidget(header);
        auto hue=bus==devices::Master?QString("palette(highlight)"):trackColor[bus].name();
        header->setStyleSheet("QPushButton {font-weight:600; color:"+hue+
            ";background:palette(base);border:1px solid #111419;} QPushButton:hover {background:palette(mid);}"
            "QPushButton:checked {background:"+hue+";color:#14171b;}");
        connect(header,&QPushButton::clicked,this,[inspect]{inspect();});
        if(bus<devices::Master){
            port=new QPushButton;
            port->setObjectName("midiChannelPort"+QString::number(bus));
            port->setMinimumHeight(w.prefs.touch?44:36);
            port->setToolTip("Set internal MIDI Out port");
            connect(port,&QPushButton::clicked,this,[this]{w.midiOutPort(bus);});
            box->addWidget(port);port->hide();
            knob=new ConsoleControl(w,bus,true);box->addWidget(knob,1);
            balanceText=label(box,"",dim,12,false,true);balanceText->setAlignment(Qt::AlignCenter);
        }else{
            master=new MasterReadout(*meter);box->addWidget(master,1);
            balanceText=label(box,"Peak   dBFS",dim,11,false,true);balanceText->setAlignment(Qt::AlignCenter);
        }
        balanceText->setFixedHeight(18);
        auto line=new QHBoxLayout;line->setSpacing(1);box->addLayout(line,4);
        fader=new ConsoleControl(w,bus,false);line->addWidget(fader,1);line->addWidget(meter);
        if(port){midiKeys=new MidiKeys(bus);line->addWidget(midiKeys,1);midiKeys->hide();}
        gainText=label(box,"",ink,14,true,true);gainText->setAlignment(Qt::AlignCenter);gainText->setFixedHeight(23);
        peakText=label(box,"",dim,11,false,true);peakText->setAlignment(Qt::AlignCenter);peakText->setFixedHeight(18);
        bottom=new QPushButton(bus<devices::Master?"Mute":"Reset peaks");bottom->setFixedHeight(34);
        bottom->setObjectName(bus<devices::Master?"mute"+QString::number(bus):"resetPeaks");
        if(bus==devices::Master)bottom->setAccessibleName("Reset all peak holds");
        bottom->setStyleSheet(
            "QPushButton { padding:4px; background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #464c55,stop:0.72 #343a42,stop:1 #2a2f36);"
            "border:1px solid #15191d;border-radius:4px;}"
            "QPushButton:hover {border-color:#788290;} QPushButton:checked,QPushButton:pressed {background:palette(highlight);color:#171a1f;}");
        if(bus<devices::Master){
            port->setStyleSheet(bottom->styleSheet());
            bottom->setCheckable(true);
            connect(bottom,&QPushButton::clicked,this,[this]{w.mute(bus);});
            w.automationMenu(bottom,{Param::Mute,bus+1});
        }else connect(bottom,&QPushButton::clicked,this,[reset]{reset();});
        box->addWidget(bottom);
    }
    void setTitle(const QString& name){
        if(name==title)return;
        title=name;
        header->setAccessibleName("Inspect "+name);
        header->setToolTip(Qt::convertFromPlainText(name));
        if(knob)bottom->setAccessibleName("Mute "+name);
        fitTitle();
    }
    void sync(bool selected){
        header->setChecked(selected);
        if(knob){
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
                port->setMinimumHeight(w.prefs.touch?44:36);
                port->setText(instrument.enabled?title:title+" · Off");
                port->setAccessibleName("MIDI Out "+port->text());
                midiKeys->sync(w.song,bus,w.tick(),w.sound.playing());
                return;
            }
            knob->sync();balanceText->setText("Pan  "+knob->display());
        }
        fader->sync();
        bool follows=bus<devices::Master && w.song.find({Param::Gain,bus+1});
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
        peakText->setText(follows?"Automation":bus<devices::Master?"Peak  "+levelText(top):"Master gain");
        meter->update();if(master)master->update();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);auto r=rect().adjusted(0,0,-1,-1);
        QLinearGradient metal(0,0,width(),0);
        metal.setColorAt(0,slab.lighter(105));metal.setColorAt(.07,slab.darker(108));
        metal.setColorAt(.77,deck.lighter(105));metal.setColorAt(.97,deck.darker(103));
        metal.setColorAt(1,bed);
        p.setPen(seam);p.setBrush(metal);p.drawRoundedRect(r,4,4);
        ui::line(p,3,1,r.right()-3,1,QColor("#515760"));
        ui::line(p,10,48,r.right()-10,48,QColor("#1a1e23"));
    }
};
}
struct Mixer::Surface final:QWidget{
    Window& w;
    std::array<Strip*,devices::Master+1> strips{};
    QScrollArea* trackViewport;
    int visibleTracks=-1;
    QWidget *console,*right,*analysis;
    Analyzer *analyzer,*masterScope;
    devices::DeviceRack* rack;
    Button* back;
    Button* backFromRack;
    QComboBox* choice;
    QCheckBox* hold;
    QToolButton* vstMenu;
    int focus=devices::Master;
    bool detail=false,showSpectrum=false;
    explicit Surface(Window& window):w(window){
        auto board=row(this,9,8);
        console=new QWidget;
        // The master never scrolls off screen. Only live track strips enter
        // the bank; a long session scrolls instead of shrinking the faders.
        auto channelsRow=row(console,0,7);
        trackViewport=new QScrollArea;
        trackViewport->setObjectName("mixerBank");
        trackViewport->setFrameShape(QFrame::NoFrame);
        trackViewport->setMinimumWidth(136);
        trackViewport->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        trackViewport->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        trackViewport->setWidgetResizable(true);
        auto bank=new QWidget;
        auto banks=row(bank,0,3);
        for(int i=0;i<=devices::Master;i++){
            strips[i]=new Strip(w,i,[this,i]{select(i);},[this]{clearPeaks();});
            if(i!=devices::Master)banks->addWidget(strips[i],1);
        }
        channelsRow->addWidget(strips[devices::Master],1);
        trackViewport->setWidget(bank);
        channelsRow->addWidget(trackViewport,3);
        board->addWidget(console,58);
        right=new QWidget;right->setMinimumWidth(334);
        auto stack=column(right);
        rack=new devices::DeviceRack;
        // The standalone rack reserves 480 px. Under Studio's transport on
        // a 512 px viewport that would push the bottom row past the client.
        rack->setMinimumHeight(406);
        stack->addWidget(rack,1);
        masterScope=new Analyzer;
        masterScope->setObjectName("emptyMasterMonitor");
        rack->setChainMonitor(masterScope);
        rack->setSynthEditor([this](int target){w.editKinu(target);});
        rack->setInsertOpener([this](int target,int id){w.editEffect(target,id);});
        rack->setCatalog([this](bool effects,int bus,int anchor,bool replace){
            w.picker(effects,bus,anchor,replace);
        });
        rack->setSession(&w.history,[this]{w.publish();});
        rack->setSampleRate(Rate);
        rack->selectBus(focus);
        rack->setPreview([this]{
            if(w.sound.playing())w.sound.publish(w.compileLive(w.song));
        });
        rack->setAudition([this](int bus,int key,int velocity){
            if(!w.sound.audition(w.song,bus,key,velocity))
                w.status->setText("No compatible 48 kHz stereo output for preview.");
        });
        auto scope=new Button(G::Spectrum,"Spectrum and waveform");
        scope->setObjectName("showAnalysis");
        rack->addHeaderControl(scope);
        connect(scope,&QToolButton::clicked,this,[this]{showSpectrum=true;fit();sync();});
        auto channels=[this]{detail=false;fit();};
        backFromRack=new Button(G::Back,"Channels");
        backFromRack->setObjectName("backToChannels");
        rack->addHeaderControl(backFromRack);
        connect(backFromRack,&QToolButton::clicked,this,channels);
        vstMenu=new QToolButton(rack);
        vstMenu->setText("VST3");vstMenu->setObjectName("vstMixer");
        vstMenu->setAccessibleName("External VST3 controls");
        rack->addHeaderControl(vstMenu);
        connect(vstMenu,&QToolButton::clicked,this,[this]{
            if(focus<0 || focus>=devices::Master)return;
            const int track=focus;
            if(w.song.tracks[track].ay.binding){w.ay->open(track);return;}
            QMenu menu(vstMenu);
            menu.addAction("Attach / relink instrument…",[this,track]{w.chooseVst(track);});
            if(w.song.tracks[track].external.binding)
                menu.addAction("Instrument parameters…",[this,track]{w.editVst(track);});
            menu.addSeparator();
            menu.addAction("Attach / relink effect…",[this,track]{w.chooseVstFx(track);});
            const auto& fx=w.song.tracks[track].externalFx;
            if(fx.source.binding){
                menu.addAction(QString("Mix %1%…").arg(fx.mix),[this,track]{
                    bool ok=false;
                    auto value=QInputDialog::getInt(this,"VST3 effect","Mix (%)",w.song.tracks[track].externalFx.mix,0,100,1,&ok);
                    if(ok)w.edit([&]{w.song.tracks[track].externalFx.mix=value;});
                });
                menu.addAction(fx.bypass?"Enable effect":"Bypass effect",[this,track]{
                    w.edit([&]{auto& item=w.song.tracks[track].externalFx;item.bypass=!item.bypass;});
                });
                menu.addAction("Detach effect",[this,track]{w.edit([&]{w.song.tracks[track].externalFx={};});});
            }
            menu.exec(vstMenu->mapToGlobal(QPoint(0,vstMenu->height())));
        });
        analysis=new QWidget;
        stack->addWidget(analysis,1);
        auto content=column(analysis,8,8);
        auto header=new QHBoxLayout;header->setSpacing(6);content->addLayout(header);
        back=button(header,G::Back,"Channels",channels);
        button(header,G::Mixer,"Instrument and effects",[this]{showSpectrum=false;fit();sync();})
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
        board->addWidget(right,42);
        analysis->hide();
        updateChannels();
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    }
    void clearPeaks(){
        for(auto& p:w.sound.monitor.peak)p.store(0);
        for(auto s:strips)s->meter->clear();
        sync();
    }
    void updateChannels(){
        int row=0;
        for(int i=0;i<=devices::Master;++i){
            const bool active=channelVisible(w.song,i);
            if(strips[i]->isHidden()==active)strips[i]->setVisible(active);
            if(!active)continue;
            const auto title=channelName(w.song,i);
            strips[i]->setTitle(title);
            if(row>=choice->count())choice->addItem(title,i);
            else if(choice->itemData(row).toInt()!=i || choice->itemText(row)!=title){
                choice->setItemText(row,title);choice->setItemData(row,i);
            }
            ++row;
        }
        while(choice->count()>row)choice->removeItem(choice->count()-1);
        if(!channelVisible(w.song,focus)){
            focus=devices::Master;
            rack->selectBus(focus);analyzer->select(focus);masterScope->select(focus);
            hold->setChecked(analyzer->hold);
            w.sound.monitor.focus.store(isVisible()?focus:-1);
        }
        if(choice->currentData().toInt()!=focus)choice->setCurrentIndex(choice->findData(focus));
        const int tracks=row-1;
        if(tracks!=visibleTracks){
            visibleTracks=tracks;
            trackViewport->widget()->setMinimumWidth(std::max(0,tracks*139-3));
            static_cast<QHBoxLayout*>(console->layout())->setStretch(1,std::max(1,std::min(tracks,5)));
            fit();
        }
    }
    void select(int i){
        if(!channelVisible(w.song,i))return;
        focus=i;detail=true;choice->setCurrentIndex(choice->findData(i));
        if(i!=devices::Master){
            if(w.mode==View::Mixer && w.track!=i){
                w.select(i,w.slot);
                w.arrange->reveal(i);
            }
            trackViewport->ensureWidgetVisible(strips[i],0,0);
        }
        rack->selectBus(i);
        analyzer->select(i);masterScope->select(i);hold->setChecked(analyzer->hold);
        w.sound.monitor.focus.store(isVisible()?i:-1);sync();fit();
        w.browser->catalog->sync();
    }
    void fit(){
        const bool small=width()<(visibleTracks?965:550);
        back->setVisible(small);
        backFromRack->setVisible(small);
        rack->setVisible(!showSpectrum);
        const bool instrument=focus>=0 && focus<devices::Master;
        const bool native=instrument && w.song.tracks[focus].ay.binding;
        vstMenu->setVisible(instrument && !w.song.rack.instruments[focus].midiPort);
        vstMenu->setText(native?"AYPLUG":"VST3");
        vstMenu->setAccessibleName(native?"Open AYPLUG instrument":"External VST3 controls");
        analysis->setVisible(showSpectrum);
        // In the compact inspector keep the output at hand wherever both
        // controls fit; the channel bank is one Back action away.
        const bool bank=visibleTracks>0 && (!small||!detail);
        trackViewport->setVisible(bank);
        console->setMaximumWidth(176+(bank?visibleTracks*175:0));
        console->setVisible(!small||!detail||width()>=570);
        right->setVisible(!small||detail);
    }
    void sync(){
        updateChannels();
        auto& m=w.sound.monitor;
        m.drain([this](auto& packet){
            analyzer->feed(packet);
            if(masterScope->isVisible())masterScope->feed(packet);
        });
        for(int i=0;i<=devices::Master;++i)
            if(!strips[i]->isHidden())strips[i]->sync(i==focus);
        auto peaks=w.sound.meters();
        if(!w.effectEditors.isEmpty())w.feedEffects(peaks);
        if(!right->isVisible())return;
        if(showSpectrum)analyzer->refresh();
        else{
            rack->setPlayhead(w.tick());
            rack->setMeters(peaks);
            rack->refresh();
            if(masterScope->isVisible())masterScope->refresh();
        }
    }
    void resizeEvent(QResizeEvent*)override{fit();}
    void paintEvent(QPaintEvent*)override{QPainter p(this);p.fillRect(rect(),floorInk);}
};
Mixer::Mixer(Window& w):Pane(w){
    surface=new Surface(w);
    column(this)->addWidget(surface);
    setMinimumWidth(548);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
}
void Mixer::inspect(int bus,int insert){
    surface->showSpectrum=false;
    surface->select(bus);
    if(insert)surface->rack->selectInsert(insert);
    else surface->rack->showDevice(devices::Page::Instrument);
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
float Mixer::peak(int bus,int channel)const{return surface->strips[bus]->meter->peak[channel];}
void Mixer::resizeEvent(QResizeEvent*){surface->fit();}
void Mixer::showEvent(QShowEvent*){surface->detail=false;surface->fit();w.sound.monitor.focus.store(surface->focus);surface->sync();}
void Mixer::hideEvent(QHideEvent*){w.sound.monitor.focus.store(-1);}
}
