// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QWidget>
#include <QPainter>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>
#include <functional>
#include "hardware.hpp"
namespace ay::ui {
class Keyboard final:public QWidget {
    int active=-1;
    QTimer fade;
    int count() const{return width()<470?14:21;}
    static constexpr int pitches[7]{0,2,4,5,7,9,11};
    int note(int slot) const {return root+12*(slot/7)+pitches[slot%7];}
    QRectF key(int i,bool dark) const {
        double w=double(width())/count();
        if(dark) return QRectF((i+.69)*w,0,w*.62,height()*.61);
        return QRectF(w*i+1,0,w-2,height()-1);
    }
    bool accidental(int i) const{return i%7!=2 && i%7!=6;}
    void trigger(int i) {
        active=qBound(0,i,127);
        if(play) play(active);
        fade.start(280);update();
    }
    void hit(QMouseEvent* e) {
        for(int dark=1;dark>=0;dark--) for(int j=0;j<count();j++) {
            if(dark && !accidental(j)) continue;
            if(key(j,dark).contains(e->position())) {
                if(note(j)+dark!=active || e->type()==QEvent::MouseButtonPress) trigger(note(j)+dark);
                return;
            }
        }
    }
public:
    int root=48;
    QColor accent;
    std::function<void(int)> play;
    explicit Keyboard(QColor ink,QWidget* parent):QWidget(parent),accent(ink) {
        setObjectName("keys");setAccessibleName("Audition piano");
        setFocusPolicy(Qt::StrongFocus);setFixedHeight(64);
        setToolTip("Play with A W S E D F T G Y H U J K. Left / right changes octave.");
        fade.setSingleShot(true);
        connect(&fade,&QTimer::timeout,this,[this]{active=-1;update();});
    }
    void reset(int base){fade.stop();active=-1;root=base;update();}
    void mousePressEvent(QMouseEvent* e) override {if(e->button()==Qt::LeftButton) hit(e);}
    void mouseMoveEvent(QMouseEvent* e) override {if(e->buttons()&Qt::LeftButton) hit(e);}
    void keyPressEvent(QKeyEvent* e) override {
        if(e->isAutoRepeat())return;
        if(e->key()==Qt::Key_Left || e->key()==Qt::Key_Right) {
            root=qBound(12,root+(e->key()==Qt::Key_Left?-12:12),84);
            update();return;
        }
        auto ch=e->text().toUpper();
        int semitone=ch.isEmpty()?-1:QString("AWSEDFTGYHUJK").indexOf(ch);
        if(semitone>=0) trigger(root+semitone);
        else QWidget::keyPressEvent(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#101113"));p.setFont(type(10));p.setPen(Qt::NoPen);
        for(int dark=0;dark<=1;dark++) for(int j=0;j<count();j++) {
            if(dark && !accidental(j))continue;
            QRectF r=key(j,dark);
            QLinearGradient g(r.topLeft(),r.bottomLeft());
            g.setColorAt(0,dark?QColor("#141519"):QColor("#9a9da0"));
            g.setColorAt(.55,dark?QColor("#37383c"):QColor("#dcdddb"));
            g.setColorAt(1,dark?QColor("#191a1d"):QColor("#dedfdd"));
            p.setBrush(note(j)+dark==active?QBrush(accent):QBrush(g));p.setPen(Qt::NoPen);
            p.drawRoundedRect(r,2,2);
            if(!dark && j%7==0) {
                p.setPen(QColor("#46474b"));
                p.drawText(r.adjusted(0,0,0,-3),Qt::AlignHCenter|Qt::AlignBottom,"C"+QString::number(note(j)/12-1));
            }
        }
        if(hasFocus()) {p.setBrush(Qt::NoBrush);p.setPen(QPen(accent,2));p.drawRect(rect());}
    }
};
}
