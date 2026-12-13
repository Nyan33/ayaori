// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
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
class Strip final:public QWidget{
    Window& w;
    int bus;
    QPushButton* header;
    QLabel *balanceText=nullptr,*gainText,*peakText;
    MasterReadout* master=nullptr;
    QPushButton* bottom;
public:
    ConsoleControl* fader;
    ConsoleControl* knob=nullptr;
    StereoMeter* meter=new StereoMeter;
    Strip(Window& host,int index,std::function<void()> inspect,std::function<void()> reset):
            w(host),bus(index){
        setMinimumWidth(127);
        auto box=column(this,10,5);
        header=new QPushButton(trackName[bus]);header->setObjectName("bus"+QString::number(bus));
        header->setAccessibleName("Inspect "+trackName[bus]);header->setToolTip("Inspect "+trackName[bus]);
        header->setCheckable(true);header->setFixedHeight(34);box->addWidget(header);
        auto hue=trackColor[bus].name();
        header->setStyleSheet("QPushButton {font-weight:600; color:"+hue+
            ";background:#20242a;border:1px solid #14171b;} QPushButton:hover {background:#323840;}"
            "QPushButton:checked {background:"+hue+";color:#14171b;}");
        connect(header,&QPushButton::clicked,this,[inspect]{inspect();});
        if(bus<3){
            knob=new ConsoleControl(w,bus,true);box->addWidget(knob,1);
            balanceText=label(box,"",dim,12,false,true);balanceText->setAlignment(Qt::AlignCenter);
        }else{
            master=new MasterReadout(*meter);box->addWidget(master,1);
            balanceText=label(box,"Peak   dBFS",dim,11,false,true);balanceText->setAlignment(Qt::AlignCenter);
        }
        balanceText->setFixedHeight(18);
        auto line=new QHBoxLayout;line->setSpacing(1);box->addLayout(line,4);
        fader=new ConsoleControl(w,bus,false);line->addWidget(fader,1);line->addWidget(meter);
        gainText=label(box,"",ink,14,true,true);gainText->setAlignment(Qt::AlignCenter);gainText->setFixedHeight(23);
        peakText=label(box,"",dim,11,false,true);peakText->setAlignment(Qt::AlignCenter);peakText->setFixedHeight(18);
        bottom=new QPushButton(bus<3?"Mute":"Reset peaks");bottom->setFixedHeight(34);
        bottom->setObjectName(bus<3?"mute"+QString::number(bus):"resetPeaks");
        bottom->setAccessibleName(bus<3?"Mute "+trackName[bus]:"Reset all peak holds");
        bottom->setStyleSheet(
            "QPushButton { padding:4px; background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #464c55,stop:0.72 #343a42,stop:1 #2a2f36);"
            "border:1px solid #15191d;border-radius:4px;}"
            "QPushButton:hover {border-color:#788290;} QPushButton:checked,QPushButton:pressed {background:#ffb85a;color:#171a1f;}");
        if(bus<3){
            bottom->setCheckable(true);
            connect(bottom,&QPushButton::clicked,this,[this]{w.mute(bus);});
            w.automationMenu(bottom,{Param::Mute,bus+1});
        }else connect(bottom,&QPushButton::clicked,this,[reset]{reset();});
        box->addWidget(bottom);
    }
    void sync(bool selected){
        header->setChecked(selected);
        fader->sync();
        if(knob){
            knob->sync();balanceText->setText(knob->display());
            bottom->setChecked(w.song.value({Param::Mute,bus+1},w.tick())!=0);
            bottom->setText(w.song.find({Param::Mute,bus+1})?"Mute · Auto":"Mute");
        }
        bool follows=bus<3 && w.song.find({Param::Gain,bus+1});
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
        peakText->setText(follows?"Automation":bus<3?"Peak  "+levelText(top):"Output");
        meter->update();if(master)master->update();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);auto r=rect().adjusted(0,0,-1,-1);
        QLinearGradient metal(0,0,width(),0);
        metal.setColorAt(0,QColor("#313740"));metal.setColorAt(.07,QColor("#2b3038"));
        metal.setColorAt(.77,QColor("#262a31"));metal.setColorAt(.97,QColor("#23272d"));
        metal.setColorAt(1,QColor("#202329"));
        p.setPen(seam);p.setBrush(metal);p.drawRoundedRect(r,4,4);
        ui::line(p,3,1,r.right()-3,1,QColor("#515760"));
        ui::line(p,10,48,r.right()-10,48,QColor("#1a1e23"));
    }
};
}
struct Mixer::Surface final:QWidget{
    Window& w;
    std::array<Strip*,4> strips{};
    QWidget *console,*right,*analysis;
    Analyzer* analyzer;
    devices::DeviceRack* rack;
    Button* back;
    Button* backFromRack;
    QComboBox* choice;
    QCheckBox* hold;
    QToolButton* vstMenu;
    int focus=3;
    bool detail=false,showSpectrum=false;
    explicit Surface(Window& window):w(window){
        auto board=row(this,9,8);
        console=new QWidget;
        auto banks=row(console,0,3);
        for(int i=0;i<4;i++){
            if(i==3)banks->addSpacing(6);
            strips[i]=new Strip(w,i,[this,i]{select(i);},[this]{clearPeaks();});
            banks->addWidget(strips[i],1);
        }
        board->addWidget(console,58);
        right=new QWidget;right->setMinimumWidth(334);
        auto stack=column(right);
        rack=new devices::DeviceRack;
        stack->addWidget(rack,1);
        rack->setSynthEditor([this](int target){w.editKinu(target);});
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
            if(focus<0 || focus>=3)return;
            const int track=focus;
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
        choice=new QComboBox;choice->setObjectName("monitorBus");choice->setAccessibleName("Monitor source");
        for(auto name:trackName)choice->addItem(name);
        choice->setCurrentIndex(focus);header->addWidget(choice,1);
        connect(choice,&QComboBox::activated,this,[this](int bus){select(bus);});
        auto windowSize=new QComboBox;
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
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    }
    void clearPeaks(){
        for(auto& p:w.sound.monitor.peak)p.store(0);
        for(auto s:strips)s->meter->clear();
        sync();
    }
    void select(int i){
        focus=i;detail=true;choice->setCurrentIndex(i);
        rack->selectBus(i);
        analyzer->select(i);hold->setChecked(analyzer->hold);
        w.sound.monitor.focus.store(isVisible()?i:-1);sync();fit();
        w.browser->catalog->sync();
    }
    void fit(){
        bool small=width()<965;
        back->setVisible(small);
        backFromRack->setVisible(small);
        rack->setVisible(!showSpectrum);
        vstMenu->setVisible(focus<3);
        analysis->setVisible(showSpectrum);
        console->setVisible(!small||!detail);
        right->setVisible(!small||detail);
    }
    void sync(){
        auto& m=w.sound.monitor;
        m.drain([this](auto& packet){analyzer->feed(packet);});
        for(int i=0;i<4;++i)strips[i]->sync(i==focus);
        auto peaks=w.sound.meters();
        if(!right->isVisible())return;
        if(showSpectrum)analyzer->refresh();
        else{
            rack->setPlayhead(w.tick());
            rack->setMeters(peaks);
            rack->refresh();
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
