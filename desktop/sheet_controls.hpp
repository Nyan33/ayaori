// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include <QDialogButtonBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QStyleOptionSpinBox>

namespace ui {
// Use the transport's up/down caps, but retain real push buttons, native
// button order, default action, shortcuts and accessibility in the sheets.
struct SheetKey final:QPushButton {
    bool primary;
    explicit SheetKey(QString title,bool accent=false):QPushButton(title),primary(accent){
        setAutoDefault(false);setFont(type(13,true));setMinimumHeight(34);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.52);
        drawKeycap(p,rect().adjusted(1,1,-1,-1),isDown(),false,underMouse(),hasFocus());
        p.setPen(primary?amber:ink);
        p.drawText(rect().translated(0,isDown()?1:0),Qt::AlignCenter,text());
    }
};
inline SheetKey* sheetKey(QDialogButtonBox* box,QString title,QDialogButtonBox::ButtonRole role){
    bool primary=role==QDialogButtonBox::AcceptRole;
    auto* key=new SheetKey(title,primary);
    box->addButton(key,role);
    if(primary)key->setDefault(true);
    return key;
}
// Some Qt styles draw near-black spin arrows over Studio's dark fields.
// Paint the pointers in the actual native hit regions, not at fixed offsets.
struct SheetNumber final:QSpinBox {
    void paintEvent(QPaintEvent* e) override{
        QSpinBox::paintEvent(e);
        QStyleOptionSpinBox o;initStyleOption(&o);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        for(bool up:{true,false}){
            const auto part=up?QStyle::SC_SpinBoxUp:QStyle::SC_SpinBoxDown;
            const auto area=style()->subControlRect(QStyle::CC_SpinBox,&o,part,this);
            if(area.isEmpty())continue;
            const bool enabled=isEnabled() && (o.stepEnabled&(up?StepUpEnabled:StepDownEnabled));
            const bool down=o.activeSubControls.testFlag(part) && o.state.testFlag(QStyle::State_Sunken);
            drawKeycap(p,area,down,false,enabled && underMouse(),false);
            const auto center=QRectF(area).center()+QPointF(0,down?1:0);
            const double a=up?1.6:-1.6;
            p.setPen(QPen(enabled?ink:low,1.45,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{center+QPointF(-3,a),center+QPointF(0,-a),center+QPointF(3,a)});
        }
    }
};
}
