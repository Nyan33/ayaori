// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "browser.hpp"
#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <algorithm>
#include <cmath>

namespace ui {
static constexpr int head=32;
void cursorLine(QPainter& p,QRect area,int first,int length,int tick){
    if(tick<first||tick>first+length)return;
    int x=area.x()+int(int64_t(tick-first)*area.width()/length);
    line(p,x,area.top(),x,area.bottom(),amber);
    p.setBrush(amber);p.setPen(Qt::NoPen);
    int y=area.y();
    p.drawPolygon(QPolygon{{x-5,y},{x+5,y},{x+5,y+5},{x,y+10},{x-5,y+5}});
}
int Arrangement::left() const{return width()<820?132:166;}
int Arrangement::tickAt(int x)const{
    return std::clamp(int(std::lround((x-left())*double(SongTicks)/(width()-left())/Step))*Step,0,SongTicks);
}
QRect Arrangement::cell(int track,int slot) const {
    const auto& tr=w.song.tracks[track];
    int first=tr.visibleStart(slot),end=tr.end(slot);
    if(resizeTrack==track){
        if(slot==resizeSlot)end=slot*ClipTicks+resizeLength;
        if(!resizeSlot && slot)first=std::max(ClipTicks,resizeLength);
    }
    int a=left()+(width()-left())*first/SongTicks;
    int b=left()+(width()-left())*end/SongTicks;
    int y=head+(height()-head)*track/3;
    int bottom=head+(height()-head)*(track+1)/3;
    return {a,y,std::max(0,b-a),bottom-y};
}
void Arrangement::paintEvent(QPaintEvent*) {
    QPainter p(this);p.fillRect(rect(),seam);
    p.fillRect(0,0,left()-1,head-1,deck);
    glyph(p,G::Arrange,QRectF(12,7,18,18),dim);
    if(left()>=150)text(p,QRect(36,0,left()-37,head),"Arrangement",ink,12,true);
    else text(p,QRect(36,0,left()-37,head),"Arrange",ink,12,true);
    ruler(p,QRect(left(),0,width()-left(),head),0,SongTicks,w.song.meter);
    if(w.sound.looping())p.fillRect(left(),0,width()-left(),2,amber);
    auto x=[&](int tick){return left()+int((width()-left())*tick/SongTicks);};
    for(int t=0;t<3;++t){
        auto color=trackColor[t];auto& source=w.song.tracks[t];
        std::optional<Track> draft;
        if(t==resizeTrack){
            draft=source;
            auto& target=draft->placements[resizeSlot];
            target.length=resizeLength;target.source=std::min(resizeLength,target.source);
        }
        const auto& track=draft?*draft:source;
        QRect r=cell(t,0);
        auto muted=w.song.value({Param::Mute,t+1},w.tick());
        p.fillRect(0,r.top(),left()-1,r.height()-1,t==w.track?slab:deck);
        p.fillRect(left(),r.top(),width()-left(),r.height()-1,bed);
        for(int tick=0;tick<SongTicks;tick+=Step){
            auto pos=w.song.meter.position(tick);
            if(!pos.part)line(p,x(tick),r.y(),x(tick),r.bottom()-1,pos.beat==1?grid:slab);
        }
        p.fillRect(0,r.top(),3,r.height()-1,color);
        text(p,QRect(14,r.top(),left()-61,r.height()),trackName[t],ink,14,true);
        auto mute=w.prefs.touch?QRect(left()-54,r.center().y()-22,44,44):QRect(left()-42,r.center().y()-12,30,24);
        p.fillRect(mute,muted?amber:t==w.track?grid:slab);
        text(p,mute,"M",muted?seam:dim,12,true,Qt::AlignCenter);
        if(w.song.find({Param::Mute,t+1}))p.fillRect(mute.x(),mute.bottom()-1,mute.width(),2,amber);
        for(int s=0;s<2;++s){
            auto clip=cell(t,s).adjusted(0,0,-1,-1);
            if(clip.width()<=0)continue;
            bool active=w.track==t&&w.slot==s;
            int title=std::min(w.prefs.touch?26:19,clip.height()/3+1);
            p.save();p.setClipRect(clip);
            QColor body=muted?QColor("#94999e"):color;
            p.fillRect(clip,body);
            p.fillRect(clip.x(),clip.y(),clip.width(),title,active?floorInk:body.darker(112));
            text(p,QRect(clip.x()+7,clip.y(),clip.width()-8,title),clipName(t,s),active?body:seam,12,true);
            line(p,clip.x(),clip.y()+title,clip.right(),clip.y()+title,body.darker(122));
            const auto& placement=track.placements[s];
            for(int tick=s*ClipTicks+placement.source;tick<track.end(s);tick+=placement.source){
                int edge=x(tick);
                if(edge<=clip.x())continue;
                p.setPen(QPen(body.darker(165),1,Qt::DashLine));p.drawLine(edge,clip.y()+title,edge,clip.bottom());
                p.setBrush(active?body:seam);p.setPen(Qt::NoPen);
                p.drawPolygon(QPolygon{{edge-3,clip.y()},{edge+3,clip.y()},{edge,clip.y()+5}});
            }
            int lo=96,hi=23;
            for(auto& n:track.clips[s].notes)if(n.tick<placement.source){
                lo=std::min(lo,n.pitch);hi=std::max(hi,n.pitch);
            }
            forEachClipNote(track,s,[&](const Note& n,int tick,int length){
                int y=clip.bottom()-5-(n.pitch-lo)*(clip.height()-title-9)/std::max(1,hi-lo);
                p.fillRect(x(tick)+1,y,std::max(1,x(tick+length)-x(tick)-2),3,QColor("#101317"));
            });
            if(active){
                p.setPen(body);p.setBrush(Qt::NoBrush);p.drawRect(clip.adjusted(0,0,-1,-1));
                line(p,clip.right()-4,clip.y()+4,clip.right()-4,clip.y()+title-4,body);
                line(p,clip.right()-7,clip.y()+4,clip.right()-7,clip.y()+title-4,body);
            }
            p.restore();
        }
    }
    cursorLine(p,QRect(left(),0,width()-left(),height()),0,SongTicks,w.tick());
}
void Arrangement::dragEnterEvent(QDragEnterEvent* e){
    if(e->source()==w.browser->view && w.browser->sample &&
       e->mimeData()->data("application/x-ayaori-sample")==QByteArray::number(w.browser->sequence))
        e->acceptProposedAction();
}
void Arrangement::dropEvent(QDropEvent* e){
    int y=int(e->position().y());
    if(e->source()!=w.browser->view || !w.browser->sample || y<head ||
       e->mimeData()->data("application/x-ayaori-sample")!=QByteArray::number(w.browser->sequence))return;
    w.browser->attach(std::clamp((y-head)*3/(height()-head),0,2));
    e->acceptProposedAction();
}
void Arrangement::mouseMoveEvent(QMouseEvent* e) {
    auto pos=e->position().toPoint();
    int x=pos.x(),y=pos.y();
    if(resizeTrack>=0){
        resizeLength=std::clamp(tickAt(x)-resizeSlot*ClipTicks,Step,SongTicks-resizeSlot*ClipTicks);
        int source=std::min(resizeLength,w.song.tracks[resizeTrack].placements[resizeSlot].source);
        const auto end=w.song.meter.position(resizeSlot*ClipTicks+resizeLength);
        w.status->setText(QString("%1    •    %2 cycles    •    End %3:%4:%5")
            .arg(clipName(resizeTrack,resizeSlot)).arg(double(resizeLength)/source,0,'g',4)
            .arg(end.bar).arg(end.beat).arg(end.part));
        update();return;
    }
    if(y<head&&x>=left()){
        setCursor(pointer(Pointer::Seek,devicePixelRatioF()));
        if(e->buttons().testFlag(Qt::LeftButton))w.seek(tickAt(x));
        return;
    }
    if(x>=left()&&y>=head){
        for(int t=0;t<3;t++)for(int s=0;s<2;s++){
            auto r=cell(t,s);
            if(r.contains(pos)&&r.right()-x<(w.prefs.touch?18:8)){
                setCursor(pointer(Pointer::Trim,devicePixelRatioF()));return;
            }
        }
    }
    unsetCursor();
}
void Arrangement::mousePressEvent(QMouseEvent* e){
    int x=int(e->position().x()),y=int(e->position().y());
    if(y<head){
        if(e->button()==Qt::RightButton&&x>=left())w.signature(tickAt(x));
        else mouseMoveEvent(e);
        return;
    }
    int t=std::clamp(((y-head+1)*3-1)/(height()-head),0,2);
    if(x>=left()-(w.prefs.touch?58:46) && x<left()){
        if(e->button()==Qt::RightButton)w.automation({Param::Mute,t+1});
        else w.mute(t);
        return;
    }
    if(e->button()!=Qt::LeftButton)return;
    for(int s=0;s<2;++s){
        auto r=cell(t,s);
        if(!r.contains(x,y))continue;
        w.select(t,s);
        if(r.right()-x<(w.prefs.touch?18:8)){
            resizeTrack=t;resizeSlot=s;resizeLength=w.song.tracks[t].placements[s].length;
        }
        return;
    }
    w.select(t,x<left()?w.slot:int(tickAt(x)>=ClipTicks));
}
void Arrangement::mouseReleaseEvent(QMouseEvent* e){
    if(resizeTrack<0)return;
    int t=resizeTrack;resizeTrack=-1;
    auto& p=w.song.tracks[t].placements[resizeSlot];
    if(p.length!=resizeLength){
        w.edit([&]{p.length=resizeLength;p.source=std::min(p.source,p.length);});
    }
    mouseMoveEvent(e);
}
void Arrangement::mouseDoubleClickEvent(QMouseEvent* e){
    if(e->button()==Qt::LeftButton&&e->position().x()>=left()&&e->position().y()>=head){
        mousePressEvent(e);resizeTrack=-1;w.changeView(View::Piano);
    }
}
}
