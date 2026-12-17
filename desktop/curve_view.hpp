// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "../automation.hpp"
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace ui::curves {
using ayaori::Automation;
using ayaori::Key;

inline QPointF between(const Key& key,QPointF from,QPointF to,double u){
    return {from.x()+(to.x()-from.x())*u,from.y()+(to.y()-from.y())*key.progress(u)};
}
inline bool bendable(const Key& key,QPointF from,QPointF to,bool touch){
    return !key.hold && from.y()!=to.y() && to.x()-from.x()>=(touch?44:25);
}
inline int hitBend(const Automation& clip,QPointF point,bool touch,auto position){
    for(int i=0;i+1<int(clip.keys.size());++i){
        auto& key=clip.keys[i];
        QPointF a=position(key),b=position(clip.keys[i+1]);
        if(bendable(key,a,b,touch) && QLineF(point,between(key,a,b,.5)).length()<(touch?11.:6.))
            return i;
    }
    return -1;
}
inline int bend(const Automation& clip,int index,int dy,bool fine){
    auto& a=clip.keys[index];
    const int direction=a.value < clip.keys[index+1].value?1:-1;
    return std::clamp(a.tension-dy*direction*(fine?1:3),-100,100);
}
// Draw exactly the easing used by the engine; diamonds are segment
// handles and circles are actual knots. Never add tessellation to the song.
inline void draw(QPainter& p,const Automation& clip,auto position,QColor color,
                 int bottom,bool touch,int selected=-1){
    const auto& keys=clip.keys;
    QPainterPath path;
    path.moveTo(position(keys.front()));
    for(size_t i=1;i<keys.size();++i){
        const auto& key=keys[i-1];
        QPointF a=position(key),b=position(keys[i]);
        if(key.hold)path.lineTo(b.x(),a.y());
        else if(key.tension){
            const int count=std::clamp(int(b.x()-a.x())/3,8,96);
            for(int j=1;j<count;++j)path.lineTo(between(key,a,b,double(j)/count));
        }
        path.lineTo(b);
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(color,1.8));p.drawPath(path);
    path.lineTo(QPointF(position(keys.back())).x(),bottom);
    path.lineTo(QPointF(position(keys.front())).x(),bottom);path.closeSubpath();
    QColor wash=color;wash.setAlpha(48);p.fillPath(path,wash);
    const double r=touch?5.:4.;
    for(size_t i=0;i+1<keys.size();++i){
        QPointF a=position(keys[i]),b=position(keys[i+1]);
        if(!bendable(keys[i],a,b,touch))continue;
        auto m=between(keys[i],a,b,.5);
        p.setBrush(keys[i].tension?color:floorInk);
        p.drawPolygon(QPolygonF{m+QPointF(0,-r),m+QPointF(r,0),m+QPointF(0,r),m+QPointF(-r,0)});
    }
    for(int i=0;i<int(keys.size());++i){
        p.setBrush(selected==i?color:floorInk);
        const double radius=selected==i?r+1:r-.5;
        p.drawEllipse(QPointF(position(keys[i])),radius,radius);
    }
}
}
