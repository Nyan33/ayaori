// SPDX-License-Identifier: GPL-3.0-only
#include "cursors.hpp"
#include "controls.hpp"
#include <QPainterPath>
#include <array>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
constexpr QPoint hot[]={{4,3},{5,25},{6,23},{16,16},{16,16},{16,16},{5,16},{16,6},{16,16}};
}
QPixmap pointerArt(Pointer mode,double ratio){
    ratio=std::clamp(ratio,1.,4.);
    const int size=int(std::ceil(32*ratio));
    QPixmap image(size,size);image.setDevicePixelRatio(ratio);image.fill(Qt::transparent);
    QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
    auto polygon=[&](std::initializer_list<QPointF> points,QColor c){
        p.setPen(QPen(seam,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(c);p.drawPolygon(QPolygonF(points));
    };
    auto stroke=[&](std::initializer_list<QPointF> points,QColor color=ink){
        for(int i=0;i<2;++i){
            p.setPen(QPen(i?color:seam,i?2.:4.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF(points));
        }
    };
    auto jewel=[&](QPoint pos,double size){
        p.setPen(QPen(seam,1.5));p.setBrush(amber);p.drawEllipse(QPointF(pos),size,size);
    };
    auto center=hot[int(mode)];
    switch(mode){
    case Pointer::Pick:
        polygon({{4,3},{5,24},{10,19},{15,28},{20,26},{15,17},{24,16}},ink);break;
    case Pointer::Pencil:
        polygon({{5,25},{7,18},{22,3},{28,9},{13,24}},ink);
        polygon({{19,6},{22,3},{28,9},{25,12}},amber);
        stroke({{9,19},{12,22}},amber);jewel(center,1.75);break;
    case Pointer::Eraser:
        polygon({{5,18},{18,5},{27,14},{16,25},{11,25}},ink);
        polygon({{5,18},{11,12},{20,21},{16,25},{11,25}},amber);
        stroke({{18,26},{26,26}});jewel(center,1.75);break;
    case Pointer::Move:
        for(int i=0;i<4;i++){
            p.translate(16,16);p.rotate(90);p.translate(-16,-16);
            polygon({{13,16},{13,10},{9,10},{16,3},{23,10},{19,10},{19,16}},ink);
        }
        jewel(center,3.8);break;
    case Pointer::Trim:
        for(int i=0;i<2;i++){
            polygon({{3,16},{10,9},{10,23}},ink);
            p.translate(32,32);p.rotate(180);
        }
        stroke({{16,6},{16,26}},amber);break;
    case Pointer::Velocity:
        polygon({{16,3},{9,10},{13,10},{13,22},{9,22},{16,29},{23,22},{19,22},{19,10},{23,10}},ink);
        jewel(center,3.3);break;
    case Pointer::Listen:
        polygon({{5,12},{10,12},{17,6},{17,26},{10,20},{5,20}},ink);
        stroke({{22,11},{25,16},{22,21}},amber);jewel(center,1.75);break;
    case Pointer::Seek:
        stroke({{16,8},{16,27}},amber);
        polygon({{9,4},{23,4},{23,10},{16,17},{9,10}},amber);break;
    case Pointer::Point:
        stroke({{3,23},{16,16},{28,8}});
        jewel(center,4.8);break;
    case Pointer::Count:break;
    }
    return image;
}
QCursor pointer(Pointer mode,double ratio){
    auto center=hot[int(mode)];
    return QCursor(pointerArt(mode,ratio),center.x(),center.y());
}
}
