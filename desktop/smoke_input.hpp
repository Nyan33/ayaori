// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWidget>
#include <QAbstractButton>
#include <cstdio>

namespace ui {
struct Window;
namespace workflow {
void pump();
bool choose(Window&,QAbstractButton*,const QString&);
}
inline void sendMouse(QWidget* widget,QPoint p,QEvent::Type type,Qt::MouseButton b=Qt::LeftButton){
    QMouseEvent event(type,p,widget->mapToGlobal(p),b,type==QEvent::MouseButtonRelease?Qt::NoButton:b,Qt::NoModifier);
    QApplication::sendEvent(widget,&event);
}
inline void tap(QWidget* widget,QPoint p,Qt::MouseButton b=Qt::LeftButton) {
    sendMouse(widget,p,QEvent::MouseButtonPress,b);sendMouse(widget,p,QEvent::MouseButtonRelease,b);
    QApplication::processEvents();
}
inline void drag(QWidget* target,QPoint start,QPoint end,Qt::KeyboardModifiers m=Qt::NoModifier){
    auto event=[&](QPoint p,QEvent::Type type,Qt::MouseButton b,Qt::MouseButtons held){
        QMouseEvent e(type,p,target->mapToGlobal(p),b,held,m);
        QApplication::sendEvent(target,&e);
    };
    event(start,QEvent::MouseButtonPress,Qt::LeftButton,Qt::LeftButton);
    event((start+end)/2,QEvent::MouseMove,Qt::NoButton,Qt::LeftButton);
    event(end,QEvent::MouseMove,Qt::NoButton,Qt::LeftButton);
    event(end,QEvent::MouseButtonRelease,Qt::LeftButton,Qt::NoButton);
    QApplication::processEvents();
}
inline void key(QWidget& w,int k,Qt::KeyboardModifiers m=Qt::NoModifier) {
    QKeyEvent press(QEvent::KeyPress,k,m),release(QEvent::KeyRelease,k,m);
    QApplication::sendEvent(&w,&press);QApplication::sendEvent(&w,&release);QApplication::processEvents();
}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"desktop workflow:%d: %s\n",__LINE__,#x);return 1;}}while(false)
}
