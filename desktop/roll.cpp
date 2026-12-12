// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QMouseEvent>
#include <QWheelEvent>
#include <algorithm>

namespace ui {
QRect Roll::gridRect() const{
    const int left=width()<840?60:82;
    const int velocityHeight=std::clamp(height()/5,42,128);
    return {left,31,width()-left,height()-31-velocityHeight-3};
}
QRect Roll::noteRect(const Note& n) const{
    auto g=gridRect();
    int r=bases[w.track]+rows-1-n.pitch;
    int x=g.x()+g.width()*n.tick/ClipTicks;
    int y=g.y()+g.height()*r/rows;
    return {x,y,g.x()+g.width()*(n.tick+n.length)/ClipTicks-x,
           g.y()+g.height()*(r+1)/rows-y};
}
void Roll::paintEvent(QPaintEvent*){
    QPainter p(this);
    auto g=gridRect();
    p.fillRect(rect(),floorInk);
    int lowPitch=bases[w.track],velY=g.bottom()+4;
    int velHeight=height()-velY;
    auto color=trackColor[w.track];
    for(int i=0;i<rows;i++){
        int pitch=lowPitch+i;
        auto y=noteRect({0,0,ClipTicks,pitch,0});
        bool black=0x54a&(1<<(pitch%12));
        p.fillRect(y,black?QColor("#1c1e23"):QColor("#25282e"));
        auto key=QRect(0,y.top(),g.x()-1,y.height());
        p.fillRect(key,black?QColor("#949aa4"):QColor("#b0b4bc"));
        if(black)p.fillRect(0,key.y(),key.width()*3/5,key.height(),deck);
        if(!black||i==0)line(p,0,key.bottom(),key.right(),key.bottom(),bed);
        if(pitch%12==0){
            line(p,g.x(),y.bottom(),g.right(),y.bottom(),slab);
            text(p,key.adjusted(0,0,-6,0),noteName(pitch),seam,std::min(12,y.height()+1),true,Qt::AlignRight|Qt::AlignVCenter);
        }
    }
    p.fillRect(0,0,g.x()-1,g.y(),deck);
    glyph(p,G::Sound,QRectF(12,6,18,18),dim);
    ruler(p,QRect(g.x(),0,g.width(),g.y()),w.slot*ClipTicks,ClipTicks,w.song.meter);
    p.fillRect(0,velY,g.x()-1,velHeight,deck);
    p.fillRect(g.x(),velY,g.width(),velHeight,bed);
    text(p,QRect(10,velY+3,g.x()-9,21),g.x()<80?"Vel.":"Velocity",dim,11,true);
    text(p,QRect(10,velY+24,g.x()-9,18),QString::number(velocity),amber,14,true,Qt::AlignLeft|Qt::AlignVCenter,true);
    for(int i=0;i<64;i+=step){
        int x=g.x()+i*g.width()/64;
        auto pos=w.song.meter.position(w.slot*ClipTicks+i*Step);
        QColor c=pos.part?QColor("#2b2e34"):pos.beat==1?QColor("#545963"):grid;
        line(p,x,g.y(),x,g.bottom(),c);line(p,x,velY,x,height(),c);
    }
    p.save();p.setClipRect(g);
    if(ghost)for(int t=0;t<3;++t)if(t!=w.track){
        auto c=trackColor[t];c.setAlpha(64);
        for(auto& n:w.song.tracks[t].clips[w.slot].notes)p.fillRect(noteRect(n).adjusted(1,2,-1,-2),c);
    }
    for(auto& n:w.clip().notes){
        auto r=noteRect(n).adjusted(1,1,-1,-1);
        p.setPen(Qt::NoPen);p.setBrush(n.id==selected?amber:color);
        p.drawRoundedRect(r,2,2);
        if(r.width()>26 && r.height()>=11)
            text(p,r.adjusted(4,0,0,0),noteName(n.pitch),seam,11,true);
        if(r.width()>15)line(p,r.right()-3,r.y()+3,r.right()-3,r.bottom()-3,color.darker(220));
    }
    p.restore();
    for(auto& n:w.clip().notes){
        int x=noteRect(n).x()+3;
        int y=height()-5-(velHeight-12)*n.velocity/127;
        auto c=n.id==selected?amber:color;
        p.setPen(c);p.drawLine(x,y,x,height()-2);p.setBrush(c);p.drawEllipse(QPoint(x,y),3,3);
    }
    cursorLine(p,QRect(g.x(),0,g.width(),height()),w.slot*ClipTicks,ClipTicks,w.tick());
}
void Roll::removeSelected(){
    if(selected>=0)w.edit([&]{std::erase_if(w.clip().notes,[this](auto n){return n.id==selected;});});
}
void Roll::mouseMoveEvent(QMouseEvent* e){
    auto g=gridRect();
    if(seeking && e->buttons().testFlag(Qt::LeftButton)){
        auto x=std::clamp(e->position().x()-g.x(),0.,double(g.width()));
        w.seek(w.slot*ClipTicks+int(x*ClipTicks/g.width()));
    }
}
void Roll::mousePressEvent(QMouseEvent* e){
    auto g=gridRect();auto pos=e->position().toPoint();
    seeking=pos.y()<g.y()&&pos.x()>=g.x();
    if(seeking){mouseMoveEvent(e);return;}
    if(pos.y()<g.top()||pos.y()>g.bottom())return;
    int pitch=bases[w.track]+rows-1-((pos.y()-g.y()+1)*rows-1)/g.height();
    if(pos.x()<g.x()){w.preview(pitch,velocity);return;}
    bool remove=e->button()==Qt::RightButton||erase;
    for(auto& n:w.clip().notes)if(noteRect(n).contains(pos)){
        selected=n.id;
        if(remove){removeSelected();return;}
        velocity=n.velocity;length=n.length/Step;
        w.preview(n.pitch,n.velocity);w.sync();return;
    }
    if(remove)return;
    int tick=(pos.x()-g.x())*64/g.width()/step*step*Step;
    Note n{w.song.nextId,tick,std::min(length*Step,ClipTicks-tick),pitch,velocity};
    selected=n.id;
    w.edit([&]{++w.song.nextId;w.clip().notes.push_back(n);});
    if(selected!=-1)w.preview(pitch,velocity);
}
void Roll::wheelEvent(QWheelEvent* e){
    auto& pitch=bases[w.track];pitch=std::clamp(pitch+(e->angleDelta().y()>0?3:-3),24,96-rows);
    update();e->accept();
}
}
