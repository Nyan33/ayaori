// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "module.hpp"
#include <QAbstractSlider>
#include <QComboBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyleOption>
#include <functional>

namespace ay::ui {
using U=uint32_t;
inline QString name(const char* x) {return QString::fromUtf8(x);}
inline QString pretty(const AyParam& p,float value) {
    if(p.labels) return name(p.labels).split('|').value(int(value-p.minimum));
    if(p.id==1) return QString::number(qRound(value*100))+" %";
    if(!value && (p.id==120 || p.id==122 || name(p.name)=="Envelope" ||
            name(p.name)=="Sweep shift")) return "Off";
    if(!value && (name(p.name)=="Linear count" || name(p.name)=="Length index")) return "Hold";
    if(value==16 && name(p.name)=="Period") return "Key";
    if(p.id==121) return QString::number(value)+" Hz";
    if(name(p.name)=="PCM Hz") return QString::number(value/1000.,'f',1)+" kHz";
    if(name(p.name)=="Level") return QString::number(value)+" / 15";
    if(name(p.name)=="Multiplier") return (value==0?"0.5":QString::number(value))+QString("×");
    return QString::number(value);
}
inline QFont type(int pixels,bool strong=true) {
    QFont f("Noto Sans");
    f.setPixelSize(pixels);f.setWeight(strong?QFont::DemiBold:QFont::Medium);
    return f;
}
class Dial final : public QAbstractSlider {
    QPoint origin;
    int start{};
public:
    bool light;
    const AyParam* parameter{};
    QString caption;
    explicit Dial(bool white,QWidget* parent):QAbstractSlider(parent),light(white) {
        setFocusPolicy(Qt::StrongFocus);setOrientation(Qt::Horizontal);setCursor(Qt::SizeVerCursor);
    }
    void assign(const AyParam& p,float val,QString title) {
        QSignalBlocker guard(this);
        parameter=&p;caption=title;
        setAccessibleName(title);setObjectName("dial"+QString::number(p.id));
        int mul=p.id==1?100:1;
        setRange(qRound(p.minimum*mul),qRound(p.maximum*mul));setValue(qRound(val*mul));
        setSingleStep(1);setPageStep(qMax(1,(maximum()-minimum())/10));
        setToolTip(name(p.name)+"  ·  "+pretty(p,val)+"\nDrag vertically or use arrow keys");
        update();
    }
    float units() const {return parameter && parameter->id==1 ? value()*.01f : float(value());}
    void mousePressEvent(QMouseEvent* e) override {
        if(e->button()!=Qt::LeftButton) return;
        origin=e->globalPosition().toPoint();start=value();setSliderDown(true);e->accept();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(!isSliderDown()) return;
        int dy=origin.y()-e->globalPosition().toPoint().y();
        auto span=e->modifiers()&Qt::ShiftModifier?600.:120.;
        setValue(start+qRound(dy*(maximum()-minimum())/span));
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(e->button()==Qt::LeftButton && isSliderDown()) {mouseMoveEvent(e);setSliderDown(false);}
    }
    void paintEvent(QPaintEvent*) override {
        if(!parameter) return;
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto scale=width()/196.;
        p.translate(width()*.5,height()*.5);p.scale(scale,scale);
        double radius=light?56.:48.;
        QColor ink=light?QColor("#212329"):QColor("#eff4f4");
        QColor face=light?QColor("#b71024"):QColor("#8ef4ec");
        p.save();
        const double norm=double(value()-minimum())/qMax(1,maximum()-minimum());
        p.rotate(-135.+270.*norm);
        p.setPen(QPen(QColor(0,0,0,120),8.,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(0,-radius*.28),QPointF(0,-radius*.78));
        p.setPen(QPen(light?QColor("#ff4040"):face,5.5,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(0,-radius*.28),QPointF(0,-radius*.78));p.restore();
        double offset=light?95.:76.;
        int minSize=qMin(29,qRound(8.5/scale));
        QFont label=type(qMax(minSize,light?22:20));
        if(QFontMetrics(label).horizontalAdvance(caption)>187)label.setStretch(82);
        p.setPen(ink);p.setFont(label);
        p.drawText(QRectF(-99,-offset-15,198,30),Qt::AlignCenter,caption);
        QFont unitsFont=type(qMax(minSize,light?24:22));
        if(QFontMetrics(unitsFont).horizontalAdvance(pretty(*parameter,units()))>187)unitsFont.setStretch(82);
        p.setFont(unitsFont);p.setPen(light?ink:face);
        p.drawText(QRectF(-99,offset-15,198,30),Qt::AlignCenter,pretty(*parameter,units()));
        if(hasFocus() || isSliderDown()) {
            p.setBrush(Qt::NoBrush);p.setPen(QPen(face,3.5));p.drawEllipse(QPointF(),radius*1.12,radius*1.12);
        }
    }
};
class Cartridge final : public QComboBox {
public:
    explicit Cartridge(QWidget* parent):QComboBox(parent) {
        setFocusPolicy(Qt::StrongFocus);setCursor(Qt::PointingHandCursor);
        setObjectName("cartridge");setAccessibleName("Cartridge preset");
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        QFont font=type(qMax(11,qRound(height()*.34)));
        int room=qRound(width()*.80);
        if(QFontMetrics(font).horizontalAdvance(currentText())>room) font.setStretch(84);
        p.setFont(font);p.setPen(QColor("#f8f6ea"));
        p.drawText(rect(),Qt::AlignCenter,QFontMetrics(font).elidedText(currentText(),Qt::ElideRight,room));
        if(hasFocus()) {
            p.setPen(QPen(QColor("#f9d79c"),1.5));
            p.drawRoundedRect(rect().adjusted(2,2,-2,-2),3,3);
        }
    }
};
class Key final : public QPushButton {
public:
    explicit Key(QWidget* parent):QPushButton(parent){setCursor(Qt::PointingHandCursor);setFocusPolicy(Qt::StrongFocus);}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(isDown()?QColor(0,0,0,90):underMouse()?QColor(255,255,255,35):QColor(0,0,0,0));
        p.setPen(hasFocus()?QPen(QColor("#ffcc83"),2):QPen(Qt::NoPen));
        double r=qMin(width(),height())*.43;
        p.drawEllipse(QPointF(width()*.5,height()*.5),r,r);
    }
};
class Chassis final : public QWidget {
    bool light;
    QImage body;
public:
    Dial* knobs[4]{};
    Key *play,*halt;
    Cartridge* slot;
    Chassis(const Module& m,bool white,QWidget* parent):QWidget(parent),light(white) {
        auto path=m.path/"Resources";
        check(!fs::is_symlink(path),"expected a local art directory");
        auto data=readBounded(path/"chassis.jpg",4*1024*1024);
        body=QImage::fromData(data.data(),int(data.size()),"JPEG");
        check(!body.isNull() && body.width()<=2400 && body.height()<=1040,"invalid chassis asset");
        slot=new Cartridge(this);
        for(auto& d:knobs) d=new Dial(light,this);
        play=new Key(this);halt=new Key(this);
        play->setObjectName("preview");play->setToolTip("Audition pattern (Space)");
        halt->setObjectName("panic");halt->setToolTip("Stop all voices (Escape)");
        for(auto k:{play,halt}) k->setAccessibleName(k->toolTip());
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
    void resizeEvent(QResizeEvent*) override {
        double f=width()/1200.;
        auto move=[&](QWidget* w,int x,int y,int dx,int dy) {
            w->setGeometry(qRound((x-dx*.5)*f),qRound((y-dy*.5)*f),qRound(dx*f),qRound(dy*f));
        };
        if(light) {
            move(slot,590,126,444,79);
            move(play,950,385,97,96);move(halt,1050,385,97,96);
            for(int j=0;j<4;j++) move(knobs[j],154+202*j,341,196,226);
        } else {
            move(slot,347,221,329,69);
            move(play,289,389,93,91);move(halt,405,389,93,91);
            for(int j=0;j<4;j++) move(knobs[j],732+222*(j%2),157+195*(j/2),196,191);
        }
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::SmoothPixmapTransform|QPainter::Antialiasing);
        p.scale(width()/1200.,height()/520.);
        QPainterPath outline;
        outline.addRoundedRect(QRectF(30,29,1140,462),light?25:58,light?25:58);
        p.setClipPath(outline);p.drawImage(QRectF(0,0,1200,520),body);
    }
};
}
