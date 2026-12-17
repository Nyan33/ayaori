// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "hardware.hpp"
#include <algorithm>
#include <QPainter>
namespace ui {
// A note group is visual and musical; it never remaps MIDI channels.
inline QColor noteGroupColor(int group0){
    static constexpr QRgb rgb[16]={
        0x83B9DE,0xF98680,0x78CBB6,0xC1A6F1,
        0xEFC16F,0x94A7EC,0xB8D27C,0xF299C0,
        0x88DADD,0xEFA37E,0xC4BCA2,0xD591E0,
        0x8EDE9E,0xE9DD80,0xA4B9D1,0xDF889B
    };
    return QColor::fromRgb(rgb[std::clamp(group0,0,15)]);
}
inline const QColor groupInk("#111419");
inline void paintGroupKey(QPainter& p,QRect key,int group0,bool down){
    p.save();p.setRenderHint(QPainter::Antialiasing);
    const bool touch=key.height()>=44;
    const auto mid=QRectF(key).center()+QPointF(0,down?1:0);
    const qreal w=touch?26:20,h=touch?20:15;
    auto tag=QRectF(mid.x()-w/2,mid.y()-h/2-1,w,h);
    p.setBrush(noteGroupColor(group0));p.setPen(Qt::NoPen);
    p.drawRoundedRect(tag,2,2);
    p.drawPolygon(QPolygonF{{mid.x()-3,tag.bottom()-.5},{mid.x()+3,tag.bottom()-.5},{mid.x(),tag.bottom()+2.5}});
    p.setPen(groupInk);p.setFont(type(touch?13:11,true));
    p.drawText(tag,Qt::AlignCenter,QString::number(group0+1));
    p.restore();
}
inline void paintGroupCell(QPainter& p,QRect key,int group0,bool current,bool hovered,bool pressed,bool focus){
    p.save();p.setRenderHint(QPainter::Antialiasing);
    hardware::row(p,key,current,hovered,pressed);
    auto tag=QRectF(key).adjusted(4,5,-4,-5).translated(0,pressed?1:0);
    p.setPen(Qt::NoPen);p.setBrush(noteGroupColor(group0));
    p.drawRoundedRect(tag,2,2);
    p.setPen(groupInk);p.setFont(type(key.height()>=44?14:12,true));
    p.drawText(tag,Qt::AlignCenter,QString::number(group0+1));
    if(current){
        // A persistent corner check, independent of hover and focus.
        const auto a=tag.topLeft();
        p.setPen(QPen(groupInk,1.7,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{a+QPointF(2.4,4.9),a+QPointF(4.5,6.8),a+QPointF(8.7,2.4)});
    }
    if(focus){
        p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#f7f8fb"),1.5));
        p.drawRoundedRect(QRectF(key).adjusted(1.6,1.6,-1.6,-1.6),3,3);
    }
    p.restore();
}
// r is the final note body inside the visible grid. Caller's clipping still applies.
// Keep slide, selected and keyboard emphasis independent. Never alter hit geometry.
inline void paintGroupNote(QPainter& p,QRect r,int group0,const QString& pitch,
                           bool slide,bool selected,bool keyboard=false){
    if(r.isEmpty())return;
    p.save();p.setClipRect(r,Qt::IntersectClip);
    const int w=r.width(),h=r.height();
    const bool small=w<8||h<8;
    const QColor group=noteGroupColor(group0);
    const QColor fill=selected?group.lighter(132):group;
    p.setPen(Qt::NoPen);p.setBrush(fill);
    if(small)p.fillRect(r,fill);
    else{p.setRenderHint(QPainter::Antialiasing);p.drawRoundedRect(QRectF(r),2,2);}
    if(selected){
        if(w>=5 && h>=6)p.fillRect(r.left(),r.top(),std::min(w,3),h,amber);
        if(small||h<11)p.fillRect(r.x(),r.y(),w,1,QColor("#fffdf8"));
        else{
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor("#fffdf8"),1.15));
            p.drawRoundedRect(QRectF(r).adjusted(.7,.7,-.7,-.7),2,2);
            p.setPen(QPen(groupInk,.95));
            p.drawRoundedRect(QRectF(r).adjusted(1.7,1.7,-1.7,-1.7),1,1);
        }
    }
    if(keyboard&&w>=5&&h>=5){
        p.fillRect(r.x()+1,r.y()+1,1,h-2,groupInk);
        p.fillRect(r.x()+2,r.y()+1,1,h-2,QColor("#fffdf8"));
    }
    const int inset=small?0:selected&&h>=11?3:1;
    const int span=slide?std::max(0,std::min({10,w-2*inset,h-2*inset-(small?2:0)})):0;
    int right=r.right()-inset;
    if(slide&&span){
        const auto x=right+1,y=r.bottom()+1-inset;
        p.setRenderHint(QPainter::Antialiasing,false);
        p.setPen(Qt::NoPen);p.setBrush(groupInk);
        // Pixel staircases stay inside even at 1–3 DIP. Never grow the note.
        if(span<=3){
            for(int dy=0;dy<span;++dy)p.fillRect(x-span+dy,y-1-dy,span-dy,1,groupInk);
        }else p.drawPolygon(QPolygon{{x-span,y},{x,y-span},{x,y}});
        right-=span+1;
    }else if(!slide&&w>15&&h>=9){
        p.fillRect(r.right()-3,r.y()+3,1,h-6,fill.darker(210));
        right=r.right()-5;
    }
    if(h>=11&&w>=15){
        const int px=h>=15?11:10;
        p.setFont(type(px,true));p.setPen(groupInk);
        const auto fm=p.fontMetrics();
        const int left=r.x()+4;
        const int usable=right-left;
        const auto number=QStringLiteral("#")+QString::number(group0+1);
        const int pw=fm.horizontalAdvance(pitch),nw=fm.horizontalAdvance(number);
        const bool fitPitch=usable>=pw;
        const bool fitGroup=usable>=pw+nw+9;
        if(fitPitch)p.drawText(QRect(left,r.y(),usable,h),Qt::AlignLeft|Qt::AlignVCenter,pitch);
        if(fitGroup)p.drawText(QRect(left,r.y(),usable,h),Qt::AlignRight|Qt::AlignVCenter,number);
    }
    p.restore();
}

}
