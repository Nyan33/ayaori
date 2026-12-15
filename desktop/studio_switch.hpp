// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "hardware.hpp"
#include <QCheckBox>

namespace ui {
// Keep QCheckBox focus, keyboard, touch and accessibility semantics. On/Off
// is textual too; the four lamp positions are distinct rendered surfaces.
struct StudioSwitch final:QCheckBox {
    StudioSwitch(QString id,QString title):QCheckBox(title){
        setObjectName(id);setAccessibleName(title);
        setFont(type(13,true));setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    }
    QSize sizeHint() const override {
        return {fontMetrics().horizontalAdvance(text())+88,std::max(40,fontMetrics().height()+12)};
    }
    QSize minimumSizeHint() const override{return sizeHint();}
    bool hitButton(const QPoint& pos) const override {return rect().contains(pos);}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(underMouse() || hasFocus()) {
            p.setPen(hasFocus()?QPen(amber,1.5):Qt::NoPen);p.setBrush(slab);
            p.drawRoundedRect(rect().adjusted(1,1,-1,-1),4,4);
        }
        hardware::formatSwitch(p,QRect(3,0,38,height()),isChecked(),isDown(),underMouse(),isEnabled());
        p.setPen(isEnabled()?ink:dim);
        p.drawText(rect().adjusted(46,0,-34,0),Qt::AlignVCenter|Qt::AlignLeft,text());
        p.setPen(isChecked() && isEnabled()?amber:dim);p.setFont(type(11,true,true));
        p.drawText(rect().adjusted(0,0,-7,0),Qt::AlignVCenter|Qt::AlignRight,isChecked()?"ON":"OFF");
    }
};
}
