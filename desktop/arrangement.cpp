// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QMouseEvent>
#include <algorithm>
#include <cmath>

namespace ui {
static constexpr int head=32;
void ruler(QPainter& p,QRect area,int first,int length){
    p.fillRect(area,bed);
    double unit=double(area.width())/length;
    for(int tick=first;tick<first+length;tick+=Step){
        int x=area.x()+int((tick-first)*unit);
        bool bar=tick%(4*PPQ)==0,beat=tick%PPQ==0;
        if(!beat && unit*Step<7)continue;
        int y=area.y()+(bar?3:beat?area.height()-8:area.height()-4);
        line(p,x,y,x,area.bottom(),beat?grid:slab);
        if(bar|| (beat && unit*PPQ>54)){
            auto s=QString::number(tick/(4*PPQ)+1);
            if(!bar)s+="."+QString::number((tick/PPQ)%4+1);
            text(p,QRect(x+6,area.y()+1,55,area.height()-1),s,bar?ink:low,12,bar,
                 Qt::AlignVCenter|Qt::AlignLeft,true);
        }
    }
}
void cursorLine(QPainter& p,QRect area,int first,int length,int tick){
    if(tick<first||tick>first+length)return;
    int x=area.x()+int(int64_t(tick-first)*area.width()/length);
    line(p,x,area.top(),x,area.bottom(),amber);
    p.setBrush(amber);p.setPen(Qt::NoPen);
    int y=area.y();
    p.drawPolygon(QPolygon{{x-5,y},{x+5,y},{x+5,y+5},{x,y+10},{x-5,y+5}});
}
int Arrangement::left() const{return width()<820?132:166;}
QRect Arrangement::cell(int track,int slot) const {
    int a=left()+(width()-left())*slot/2;
    int b=left()+(width()-left())*(slot+1)/2;
    int y=head+(height()-head)*track/3;
    int end=head+(height()-head)*(track+1)/3;
    return {a,y,b-a,end-y};
}
void Arrangement::paintEvent(QPaintEvent*) {
    QPainter p(this);p.fillRect(rect(),seam);
    p.fillRect(0,0,left()-1,head-1,deck);
    glyph(p,G::Arrange,QRectF(12,7,18,18),dim);
    text(p,QRect(36,0,left()-37,head),"Arrangement",ink,12,true);
    ruler(p,QRect(left(),0,width()-left(),head),0,SongTicks);
    if(w.sound.looping())p.fillRect(left(),0,width()-left(),2,amber);
    for(int t=0;t<3;++t){
        auto color=trackColor[t];auto& track=w.song.tracks[t];
        QRect r=cell(t,0);
        auto muted=w.song.value({Param::Mute,t+1},w.tick());
        p.fillRect(0,r.top(),left()-1,r.height()-1,t==w.track?slab:deck);
        p.fillRect(0,r.top(),3,r.height()-1,color);
        text(p,QRect(14,r.top(),left()-61,r.height()),trackName[t],ink,14,true);
        auto mute=QRect(left()-42,r.center().y()-12,30,24);
        p.fillRect(mute,muted?amber:t==w.track?grid:slab);
        text(p,mute,"M",muted?seam:dim,12,true,Qt::AlignCenter);
        if(w.song.find({Param::Mute,t+1}))p.fillRect(mute.x(),mute.bottom()-1,30,2,amber);
        for(int s=0;s<2;++s){
            auto clip=cell(t,s).adjusted(0,0,-1,-1);
            bool active=w.track==t&&w.slot==s;
            int title=std::min(20,clip.height()/3+1);
            p.save();p.setClipRect(clip);
            if(muted)p.setOpacity(.48);
            QColor body=color.darker(345);p.fillRect(clip,body);
            p.fillRect(clip.x(),clip.y(),clip.width(),title,active?color:color.darker(237));
            text(p,QRect(clip.x()+7,clip.y(),clip.width()-8,title),clipName(t,s),active?seam:ink,12,true);
            for(int i=1;i<4;i++){
                int x=clip.x()+clip.width()*i/4;
                line(p,x,clip.y()+title,x,clip.bottom(),body.darker(137));
            }
            const auto& notes=track.clips[s].notes;
            int lo=96,hi=23;
            for(auto& n:notes){lo=std::min(lo,n.pitch);hi=std::max(hi,n.pitch);}
            for(auto& n:notes){
                int y=clip.bottom()-5-(n.pitch-lo)*(clip.height()-title-9)/std::max(1,hi-lo);
                int x=clip.x()+clip.width()*n.tick/ClipTicks;
                p.fillRect(x+1,y,std::max(1,clip.width()*n.length/ClipTicks-2),3,color);
            }
            if(active){p.setPen(color);p.setBrush(Qt::NoBrush);p.drawRect(clip.adjusted(0,0,-1,-1));}
            p.restore();
        }
    }
    cursorLine(p,QRect(left(),0,width()-left(),height()),0,SongTicks,w.tick());
}
void Arrangement::mouseMoveEvent(QMouseEvent* e) {
    if(e->buttons().testFlag(Qt::LeftButton) && e->position().y()<head && e->position().x()>=left())
        w.seek(int((e->position().x()-left())*SongTicks/(width()-left())));
}
void Arrangement::mousePressEvent(QMouseEvent* e){
    int x=int(e->position().x()),y=int(e->position().y());
    if(y<head){mouseMoveEvent(e);return;}
    int track=std::clamp((y-head)*3/(height()-head),0,2);
    if(x>=left()-46 && x<left()){
        if(e->button()==Qt::RightButton)w.automation({Param::Mute,track+1});
        else w.mute(track);
        return;
    }
    if(e->button()==Qt::LeftButton)w.select(track,x<left()?w.slot:int(x>=cell(track,1).x()));
}
void Arrangement::mouseDoubleClickEvent(QMouseEvent* e){
    if(e->button()==Qt::LeftButton&&e->position().x()>=left()&&e->position().y()>=head){
        mousePressEvent(e);w.changeView(View::Piano);
    }
}
}
