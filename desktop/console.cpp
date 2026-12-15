// SPDX-License-Identifier: GPL-3.0-only
#include "src/devices/ui/finish_art.hpp"
#include "console.hpp"
#include "channels.hpp"
#include "control_lane.hpp"
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ui {
QString levelText(float v,int decimals){
    return v<.00001f?QString("−∞"):QString::number(20*std::log10(v),'f',decimals);
}
ConsoleControl::ConsoleControl(Window& window,int index,bool pan):
    QSlider(pan?Qt::Horizontal:Qt::Vertical),w(window),bus(index),balance(pan),
    art(pan?":/console/ayaori-knob.png":":/console/branding/fader.png"){
    setObjectName((pan?"balance":"gain")+QString::number(index));
    setAccessibleName(channelName(w.song,bus)+(pan?" balance":" gain"));
    setFocusPolicy(Qt::StrongFocus);setRange(0,100);setPageStep(10);
    setCursor(Qt::SizeVerCursor);
    if(pan){setMinimumHeight(61);setMaximumHeight(116);}
    else setMinimumHeight(136);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    w.automationMenu(this,target());
    connect(this,&QSlider::valueChanged,this,[this](int value){
        if(automated){sync();return;}
        if(before){
            Song copy=*before;assign(copy,value);
            w.sound.publish(w.compileLive(copy));w.mixer->sync();
        }else w.edit([&]{assign(w.song,value);});
    });
}
Target ConsoleControl::target() const{
    if(!balance && bus<devices::Master)return {Param::Gain,bus+1};
    return controlTarget(devices::stripKey(bus,balance?devices::Native::Pan:devices::Native::Gain));
}
int ConsoleControl::read(const Song& song) const{
    if(automated && bound(target()))return int(std::lround(100.*song.value(target(),w.tick())/ControlScale));
    if(bus==devices::Master)return balance?song.rack.routing.masterPan:song.master;
    if(bus>=devices::FirstBus){
        const auto& group=song.rack.routing.groups[bus-devices::FirstBus];
        return balance?group.pan:group.gain;
    }
    return balance?song.tracks[bus].balance:song.value({Param::Gain,bus+1},w.tick());
}
void ConsoleControl::assign(Song& song,int value){
    if(bus==devices::Master)(balance?song.rack.routing.masterPan:song.master)=value;
    else if(bus>=devices::FirstBus){
        auto& group=song.rack.routing.groups[bus-devices::FirstBus];
        (balance?group.pan:group.gain)=value;
    }
    else if(balance)song.tracks[bus].balance=value;
    else song.tracks[bus].gain=value;
}
void ConsoleControl::sync(){
    if(before)return;
    const bool follows=w.song.find(target());
    const auto name=channelName(w.song,bus)+(balance?" balance":" gain");
    const bool changed=name!=accessibleName() || automated!=follows;
    if(changed){
        automated=follows;
        setAccessibleName(name);
        setCursor(follows?Qt::ArrowCursor:Qt::SizeVerCursor);
        update();
    }
    QSignalBlocker b(this);
    int next=read(w.song);
    if(changed || next!=value() || toolTip().isEmpty()){
        setValue(next);
        setToolTip(accessibleName()+"    "+display()+
            (automated?"\nClick to edit automation.":"\nDrag vertically. Shift: fine. Double-click: reset."));
    }
}
QString ConsoleControl::display() const{
    if(balance)return value()==50?"Centre":QString("%1 %2").arg(value()<50?"L":"R").arg(std::abs(value()-50)*2);
    return levelText(.01f*value())+" dB";
}
int ConsoleControl::railMargin() const{return std::clamp(height()/9,24,44);}
int ConsoleControl::capCentre(int v) const{
    int m=railMargin();return height()-m-int(std::lround((height()-m*2)*std::sqrt(v/100.)));
}
void ConsoleControl::moveTo(int y,bool fine){
    int m=railMargin();
    if(balance || fine){
        setValue(initial+int(std::lround((origin-y)*(fine?.14:.66))));return;
    }
    auto norm=std::clamp((height()-m-y+offset)/double(height()-2*m),0.,1.);
    setValue(int(std::lround(100*norm*norm)));
}
bool ConsoleControl::event(QEvent* e){
    keyboard.observe(e);
    const auto kind=e->type();
    if(before && (kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate ||
                  kind==QEvent::TouchCancel || kind==QEvent::UngrabMouse))cancel();
    return QSlider::event(e);
}
void ConsoleControl::mousePressEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton)return;
    setFocus();
    if(automated){w.automation(target());return;}
    before=w.song;initial=value();origin=e->position().toPoint().y();
    offset=origin-capCentre(value());
    if(!balance && std::abs(offset)>railMargin()){
        offset=0;moveTo(origin,e->modifiers()&Qt::ShiftModifier);
    }
    update();
}
void ConsoleControl::mouseMoveEvent(QMouseEvent* e){
    if(before)moveTo(e->position().toPoint().y(),e->modifiers()&Qt::ShiftModifier);
}
void ConsoleControl::mouseReleaseEvent(QMouseEvent* e){
    if(!before || e->button()!=Qt::LeftButton)return;
    moveTo(e->position().toPoint().y(),e->modifiers()&Qt::ShiftModifier);
    bool current=w.song==*before;before.reset();
    int next=value();
    if(current && read(w.song)!=next)w.edit([&]{assign(w.song,next);});
    else w.publish();
    update();
}
bool ConsoleControl::cancel(){
    if(!before)return false;
    before.reset();w.publish();return true;
}
void ConsoleControl::mouseDoubleClickEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton || automated)return;
    before.reset();setValue(balance?50:bus>=devices::Master?100:76);
}
void ConsoleControl::wheelEvent(QWheelEvent* e){
    if(before || automated){e->ignore();return;}
    int amount=e->angleDelta().y();
    if(amount)setValue(value()+(amount>0?1:-1)*(e->modifiers()&Qt::ShiftModifier?1:3));
    e->accept();
}
void ConsoleControl::keyPressEvent(QKeyEvent* e){
    if(before || automated){e->ignore();return;}
    QSlider::keyPressEvent(e);
}
void ConsoleControl::paintEvent(QPaintEvent*){
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setRenderHint(QPainter::SmoothPixmapTransform);
    if(balance)paintDial(p);else paintRail(p);
    if(keyboard.visible(this)){
        p.setBrush(Qt::NoBrush);p.setPen(QPen(ink,1.4));
        p.drawRoundedRect(rect().adjusted(1,1,-2,-2),5,5);
    }
}
void ConsoleControl::paintDial(QPainter& p){
    int n=std::min(width()-18,height()-9);
    auto r=QRect((width()-n)/2,(height()-n)/2,n,n);
    int frame=int(std::lround(value()*.6));
    p.drawPixmap(r,devices::finishArt("dial.png",art),QRect((frame%8)*128,(frame/8)*128,128,128));
    QRectF arc=r.adjusted(-1,-1,1,1);
    p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#535962"),1.8));
    p.drawArc(arc,225*16,-270*16);
    p.setPen(QPen((bus>devices::Master?sea:bus==devices::Master?amber:trackColor[bus]),2.2));
    p.drawArc(arc,90*16,int(std::lround((50-value())*2.7*16)));
    line(p,r.center().x(),r.top()-4,r.center().x(),r.top(),amber);
    if(width()>n+38){
        text(p,QRect(0,r.bottom()-18,r.left(),18),"L",low,10,true,Qt::AlignCenter);
        text(p,QRect(r.right(),r.bottom()-18,width()-r.right(),18),"R",low,10,true,Qt::AlignCenter);
    }
}
void ConsoleControl::paintRail(QPainter& p){
    const int m=railMargin();
    // Reserve room for the dB legends even at the narrowest strip width.
    int cap=std::clamp(std::min(m*6/5,width()-37),27,51);
    int x=width()/2+12,y=capCentre(value());
    auto rail=QRectF(x-5,m-8,10,height()-2*m+16);
    p.setBrush(QColor("#0d0f12"));p.setPen(QPen(QColor("#565b63"),1));p.drawRoundedRect(rail,5,5);
    p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#050607"),2));
    p.drawRoundedRect(rail.adjusted(1,1,-1,-1),4,4);
    int last=-100;
    for(int db:{0,1,2,3,4,5,6,8,10,12,16,20,24,30,36,40,90}){
        double amplitude=db==90?0.:std::pow(10.,-db/20.);
        int at=height()-m-int(std::lround((height()-2*m)*std::sqrt(amplitude)));
        bool big=db==0||db==3||db==6||db==12||db==20||db==30||db==90;
        if(big && at-last>=14){
            auto s=db==90?QString("−∞"):db?QString("−%1").arg(db):QString("0");
            text(p,QRect(0,at-8,x-std::max(21,cap/2+9),16),s,db?dim:ink,10,false,Qt::AlignRight|Qt::AlignVCenter,true);
            last=at;
        }
        line(p,x-(big?18:13),at,x-9,at,big?low:grid);
        line(p,x+9,at,x+(big?18:13),at,big?low:grid);
    }
    auto target=QRect(x-cap/2,y-cap*3/4,cap,cap*3/2);
    p.setPen(Qt::NoPen);
    for(int i=6;i>=0;--i){
        p.setBrush(QColor(0,0,0,13+5*(6-i)));
        p.drawRoundedRect(target.adjusted(4-i,6-i,i-2,i),i+2,i+2);
    }
    auto stripe=automated ? amber : (bus>devices::Master?sea:bus==devices::Master?amber:trackColor[bus]);
    line(p,x-cap/2-5,y,x+cap/2+5,y,stripe);
    p.drawPixmap(target,devices::finishArt("fader.png",art));
}
}
