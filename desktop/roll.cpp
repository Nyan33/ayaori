// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QMouseEvent>
#include <QTouchEvent>
#include <QLineF>
#include <QWheelEvent>
#include <algorithm>
#include <QKeyEvent>
#include <cmath>

namespace ui {
int Roll::localTime() const {
    const auto& t=w.song.tracks[w.track];
    int tick=w.tick();
    if(tick<t.visibleStart(w.slot) || tick>=t.end(w.slot))return -1;
    return (tick-w.slot*ClipTicks)%t.placements[w.slot].source;
}
int Roll::sourceAt(QPoint p) const {
    auto g=gridRect();
    return std::clamp(int(std::lround((p.x()-g.x())*64./g.width()))*Step,Step,ClipTicks);
}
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
    const Clip& display=drag?drag->draft:w.clip();
    for(int i=0;i<rows;i++){
        int pitch=lowPitch+i;
        auto y=noteRect({0,0,ClipTicks,pitch,0});
        bool black=0x54a&(1<<(pitch%12));
        p.fillRect(y,black?QColor("#1c1e23"):QColor("#25282e"));
        auto key=QRect(0,y.top(),g.x()-1,y.height());
        p.fillRect(key,black?QColor("#949aa4"):QColor("#b0b4bc"));
        if(black)p.fillRect(0,key.y(),key.width()*3/5,key.height(),deck);
        if(armed())paintLiveKey(p,key,pitch,black);
        if(!black||i==0)line(p,0,key.bottom(),key.right(),key.bottom(),bed);
        if(pitch%12==0){
            line(p,g.x(),y.bottom(),g.right(),y.bottom(),slab);
            text(p,key.adjusted(0,0,-6,0),noteName(pitch),seam,std::min(12,y.height()+1),true,Qt::AlignRight|Qt::AlignVCenter);
        }
    }
    p.fillRect(0,0,g.x()-1,g.y(),deck);
    glyph(p,G::Sound,QRectF(12,6,18,18),w.prefs.audition?amber:low);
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
    for(auto& n:display.notes){
        auto r=noteRect(n).adjusted(1,1,-1,-1);
        p.setPen(Qt::NoPen);p.setBrush(n.id==selected && activeSlide<0?amber:color);
        p.drawRoundedRect(r,2,2);
        if(r.width()>26 && r.height()>=11)
            text(p,r.adjusted(4,0,0,0),noteName(n.pitch),seam,11,true);
        if(r.width()>15)line(p,r.right()-3,r.y()+3,r.right()-3,r.bottom()-3,color.darker(220));
    }
    #ifdef AYAORI_HAS_NOTE_SLIDES
    paintSlides(p,display);
    #endif
    p.restore();
    for(auto& n:display.notes){
        int x=noteRect(n).x()+3;
        int y=height()-5-(velHeight-12)*n.velocity/127;
        auto c=n.id==selected?amber:color;
        p.setPen(c);p.drawLine(x,y,x,height()-2);p.setBrush(c);p.drawEllipse(QPoint(x,y),3,3);
    }
    auto placement=w.song.tracks[w.track].placements[w.slot];
    int end=sourcePreview>0?sourcePreview:placement.source;
    int x=g.x()+g.width()*end/ClipTicks;
    if(end<ClipTicks){
        p.fillRect(x,0,width()-x,height(),QColor(12,14,18,161));
        line(p,x,0,x,height(),amber);
    }
    p.setBrush(amber);p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygon{{x-12,2},{x-1,2},{x-1,14}});
    cursorLine(p,QRect(g.x(),0,g.width(),height()),0,ClipTicks,localTime());
}
void Roll::changeTool(Tool next){
    cancel();tool=next;
    if(tool==Glide)w.status->setText("Drag across a held note’s time to slide    •    Double-click target    Properties    •    Right-click    Delete slide");
    w.sync();setFocus();updatePointer(mapFromGlobal(QCursor::pos()));
}
void Roll::cancel(){
    if(keys.pointer)keySource(keys.pointer,0,PointerKey,0);
    drag.reset();keyScroll.reset();pinch.reset();finger=false;
    seeking=false;sourcePreview=-1;update();
}
int Roll::pitchAt(QPoint p) const {
    auto g=gridRect();
    return std::clamp(bases[w.track]+rows-1-int(std::floor(((p.y()-g.y()+1)*rows-1)/double(g.height()))),24,95);
}
int Roll::hit(QPoint p,bool velocities)const {
    const auto& notes=w.clip().notes;
    int best=-1;
    double score=1e6;
    for(int i=int(notes.size())-1;i>=0;--i){
        auto r=noteRect(notes[i]);
        if(!velocities){if(r.contains(p))return i;continue;}
        int dx=std::abs(p.x()-r.x()-3);
        if(dx>(w.prefs.touch?14:9))continue;
        int y=height()-5-(height()-gridRect().bottom()-16)*notes[i].velocity/127;
        double d=dx*40+std::abs(p.y()-y);
        if(d<score){score=d;best=i;}
    }
    return best;
}
void Roll::updatePointer(QPoint pos){
    auto g=gridRect();
    Pointer icon=Pointer::Pick;
    if(drag){
        switch(drag->action){
        case Action::Erase: icon=Pointer::Eraser;break;
        case Action::Trim: icon=Pointer::Trim;break;
        case Action::Velocity: icon=Pointer::Velocity;break;
        case Action::Draw: icon=Pointer::Pencil;break;
        case Action::Slide:
#ifdef AYAORI_HAS_NOTE_SLIDES
            icon=drag->slideOp==Drag::Move?Pointer::Move:drag->slideOp==Drag::Resize?Pointer::Trim:Pointer::Point;
#else
            icon=Pointer::Point;
#endif
            break;
        default:icon=Pointer::Move;
        }
    }else if(pos.y()<g.top())icon=pos.x()<g.left()?Pointer::Listen:Pointer::Seek;
    else if(pos.y()>g.bottom())icon=Pointer::Velocity;
    else if(pos.x()<g.x())icon=Pointer::Listen;
    else if(tool==Erase)icon=Pointer::Eraser;
#ifdef AYAORI_HAS_NOTE_SLIDES
    else if(auto s=hitSlide(pos))icon=s->edge?Pointer::Trim:Pointer::Move;
#endif
    else if(tool==Glide)icon=Pointer::Point;
    else if(int i=hit(pos);i>=0){
        auto r=noteRect(w.clip().notes[i]);
        icon=r.right()-pos.x()<std::min(w.prefs.touch?15:7,r.width()/3)?Pointer::Trim:Pointer::Move;
    }else if(tool==Draw)icon=Pointer::Pencil;
    if(hover!=icon){hover=icon;setCursor(pointer(icon,devicePixelRatioF()));}
}
void Roll::removeSelected(){
    cancel();
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(activeSlide>=0){
        int index=activeSlide;activeSlide=-1;
        w.edit([&]{for(auto& n:w.clip().notes)if(n.id==selected&&index<int(n.slides.size()))
            n.slides.erase(n.slides.begin()+index);});
        return;
    }
#endif
    if(selected>=0)w.edit([&]{std::erase_if(w.clip().notes,[this](auto n){return n.id==selected;});});
}
void Roll::copySelected(bool cut){
    // Slides are part of the parent note, never independent Note Ons.
    if(activeSlide>=0){w.status->setText("Select the held note to copy it with all its slides.");return;}
    for(auto& n:w.clip().notes)if(n.id==selected){
        copied=n;if(cut)removeSelected();return;
    }
}
void Roll::paste(){
    if(!copied)return;
    cancel();
    activeSlide=-1;
    auto n=*copied;int unit=step*Step;
    n.tick=std::clamp(localTime()/unit*unit,0,ClipTicks-n.length);
    n.id=selected=w.song.nextId;
    w.edit([&]{++w.song.nextId;w.clip().notes.push_back(n);});
}
void Roll::changeSelected(int deltaTick,int deltaPitch){
    if(drag)return;
    for(auto& n:w.clip().notes)if(n.id==selected){
        auto next=n;
#ifdef AYAORI_HAS_NOTE_SLIDES
        if(activeSlide>=0 && activeSlide<int(n.slides.size())){
            auto& g=next.slides[activeSlide];
            int lo=activeSlide?next.slides[activeSlide-1].offset+next.slides[activeSlide-1].length:0;
            int hi=activeSlide+1<int(next.slides.size())?next.slides[activeSlide+1].offset:next.length;
            g.offset=std::clamp(g.offset+deltaTick,lo,hi-g.length);
            if(deltaPitch)g.pitch=std::clamp(pitchAt(slideRect(n,activeSlide).center())+deltaPitch,24,95);
            w.edit([&]{n=next;});return;
        }
#endif
        next.tick=std::clamp(n.tick+deltaTick,0,ClipTicks-n.length);
        next.pitch=std::clamp(n.pitch+deltaPitch,24,95);
        w.edit([&]{n=next;});
        if(deltaPitch)w.preview(next.pitch,next.velocity);
        return;
    }
}
void Roll::keyPressEvent(QKeyEvent* e){
    if(typing(e,true))return;
    int pitch=e->modifiers()&Qt::ShiftModifier?12:1;
    switch(e->key()){
#ifdef AYAORI_HAS_NOTE_SLIDES
    case Qt::Key_S:if(canGlide())changeTool(tool==Glide?Draw:Glide);break;
#endif
    case Qt::Key_V:changeTool(Select);break;
    case Qt::Key_B:changeTool(Draw);break;
    case Qt::Key_E:changeTool(Erase);break;
    case Qt::Key_Up:changeSelected(0,pitch);break;
    case Qt::Key_Down:changeSelected(0,-pitch);break;
    case Qt::Key_Left:changeSelected(-step*Step,0);break;
    case Qt::Key_Right:changeSelected(step*Step,0);break;
    default:QWidget::keyPressEvent(e);
    }
}
bool Roll::event(QEvent* e){
    const auto kind=e->type();
    if(armed() && (kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate || kind==QEvent::Hide))releaseKeys();
    if(kind==QEvent::TouchCancel){cancel();e->accept();return true;}
    if((kind!=QEvent::TouchBegin && kind!=QEvent::TouchUpdate && kind!=QEvent::TouchEnd) ||
       !testAttribute(Qt::WA_AcceptTouchEvents))return QWidget::event(e);
    auto* touch=static_cast<QTouchEvent*>(e);
    const auto& points=touch->points();
    e->accept();
    if(kind==QEvent::TouchBegin)cancel();
    if(points.isEmpty()){cancel();return true;}
    auto local=[&](int i){return mapFromGlobal(points[i].globalPosition());};
    if(points.size()>1 || pinch){
        // A second finger cancels the draft, even if both contacts lift in
        // the same frame. Never reinterpret the last finger as a new note.
        if(kind==QEvent::TouchEnd){cancel();return true;}
        if(points.size()<2)return true;
        const auto g=gridRect();
        double y=((local(0).y()+local(1).y())*.5-g.top())/g.height();
        double span=std::max(24.,double(QLineF(local(0),local(1)).length()));
        auto& base=bases[w.track];
        if(!pinch){
            cancel();
            pinch=Pinch{rows*span,base+rows*(1.-y)};
            w.sync();
        }else if(points[0].state()!=QEventPoint::State::Released &&
                points[1].state()!=QEventPoint::State::Released){
            rows=std::clamp(int(std::lround(pinch->heightSpan/span)),8,32);
            base=std::clamp(int(std::lround(pinch->anchorPitch-rows*(1.-y))),24,96-rows);
            for(auto& low:bases)low=std::clamp(low,24,96-rows);
            update();
        }
        return true;
    }
    const bool begin=kind==QEvent::TouchBegin,end=kind==QEvent::TouchEnd;
    if(!begin&&!finger)return true;
    QMouseEvent pointer(begin?QEvent::MouseButtonPress:end?QEvent::MouseButtonRelease:QEvent::MouseMove,
                        local(0),points[0].globalPosition(),begin||end?Qt::LeftButton:Qt::NoButton,
                        end?Qt::NoButton:Qt::LeftButton,touch->modifiers());
    if(begin){mousePressEvent(&pointer);finger=true;}
    else if(end){mouseReleaseEvent(&pointer);finger=false;}
    else mouseMoveEvent(&pointer);
    return true;
}
void Roll::mouseMoveEvent(QMouseEvent* e){
    auto g=gridRect();
    auto pos=e->position().toPoint();
    int edge=g.x()+g.width()*w.song.tracks[w.track].placements[w.slot].source/ClipTicks;
    if(keys.pointer) {
        keySource(keys.pointer,pos.x()<g.x() && pos.y()>=g.y() && pos.y()<=g.bottom()?pitchAt(pos):0,PointerKey,velocity);
        return;
    }
    if(keyScroll){
        int dy=int(std::lround((pos.y()-keyScroll->pressY)*double(rows)/g.height()));
        bases[w.track]=std::clamp(keyScroll->base+dy,24,96-rows);
        update();return;
    }
    if(sourcePreview>0){sourcePreview=sourceAt(pos);update();return;}
    if(pos.y()<g.y() && std::abs(pos.x()-edge)<11){
        hover=Pointer::Trim;setCursor(pointer(hover,devicePixelRatioF()));return;
    }
    updatePointer(pos);
    if(seeking && e->buttons().testFlag(Qt::LeftButton)){
        auto x=std::clamp(e->position().x()-g.x(),0.,double(g.width()));
        w.seek(w.slot*ClipTicks+int(x*ClipTicks/g.width()));
        return;
    }
    if(!drag)return;
    auto& d=*drag;
    int unit=step*Step;
    int dx=int(std::lround((pos.x()-d.press.x())*double(ClipTicks)/g.width()/unit))*unit;
    auto& notes=d.draft.notes;
    if(d.action==Action::Erase){
        std::erase_if(notes,[&](auto& n){return noteRect(n).contains(pos);});update();return;
    }
    auto it=std::find_if(notes.begin(),notes.end(),[this](auto n){return n.id==selected;});
    if(it==notes.end())return;
    auto& n=*it;
    switch(d.action){
    case Action::Move:case Action::Copy:{
        auto newPitch=std::clamp(d.anchor.pitch+pitchAt(pos)-pitchAt(d.press),24,95);
        n.tick=std::clamp(d.anchor.tick+dx,0,ClipTicks-d.anchor.length);
        if(n.pitch!=newPitch){n.pitch=newPitch;w.preview(n.pitch,n.velocity);}
        break;
    }
    case Action::Trim:{
        int minLength=Step;
#ifdef AYAORI_HAS_NOTE_SLIDES
        if(!n.slides.empty())minLength=n.slides.back().offset+n.slides.back().length;
#endif
        n.length=std::clamp(d.anchor.length+dx,minLength,ClipTicks-d.anchor.tick);break;
    }
    case Action::Draw:
        if(std::abs(pos.x()-d.press.x())>4){
            int end=unit*int(std::lround((pos.x()-g.x())*double(ClipTicks)/g.width()/unit));
            n.length=std::clamp(end-n.tick,Step,ClipTicks-n.tick);
        }
        break;
    case Action::Velocity:{
        const int h=height()-g.bottom()-16;
        n.velocity=std::clamp(int(std::lround((height()-5-pos.y())*127./h)),1,127);
        break;
    }
    case Action::Slide:
#ifdef AYAORI_HAS_NOTE_SLIDES
        updateSlide(pos);updateSlideReadout(n);update();return;
#endif
        break;
    case Action::Erase:break;
    }
    w.values->setText(noteName(n.pitch)+QString("    Length  %1/16     Velocity  %2").arg(n.length/Step).arg(n.velocity));
    update();
}
void Roll::mousePressEvent(QMouseEvent* e){
    setFocus();cancel();
    auto g=gridRect();auto pos=e->position().toPoint();
    if(pos.y()<g.y() && pos.x()<g.x()){
        auto options=w.prefs;options.audition=!options.audition;
        if(writePreferences(w.settingsPath,options)){w.prefs=options;update();}
        return;
    }
    auto& placement=w.song.tracks[w.track].placements[w.slot];
    int edge=g.x()+g.width()*placement.source/ClipTicks;
    if(pos.y()<g.y() && pos.x()>=g.x() && (e->button()==Qt::RightButton || std::abs(pos.x()-edge)<11)){
        sourcePreview=e->button()==Qt::RightButton?sourceAt(pos):placement.source;
        update();return;
    }
    seeking=pos.y()<g.y() && pos.x()>=g.x();
    if(seeking){mouseMoveEvent(e);return;}
    bool velocities=pos.y()>g.bottom();
    int pitch=pitchAt(pos);
    if(pos.x()<g.x()){
        if(!velocities && armed() && e->button()==Qt::LeftButton)
            keySource(keys.pointer,pitch,PointerKey,velocity);
        else if(!velocities && w.prefs.touch && e->button()==Qt::LeftButton)
            keyScroll=Scroll{pos.y(),bases[w.track]};
        else if(!velocities)w.preview(pitch,velocity);
        return;
    }
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(!velocities && canGlide() && startSlide(pos,e->button()==Qt::RightButton||tool==Erase))return;
#endif
    activeSlide=-1;
    bool remove=e->button()==Qt::RightButton || tool==Erase;
    int i=hit(pos,velocities);
    auto& clip=w.clip();auto& notes=clip.notes;
    Note n{};
    Action action;
    if(i>=0){
        n=notes[i];
        if(velocities)action=Action::Velocity;
        else if(remove)action=Action::Erase;
        else if(e->modifiers().testFlag(Qt::ControlModifier)){action=Action::Copy;n.id=w.song.nextId;}
        else {
            auto r=noteRect(n);
            action=r.right()-pos.x()<std::min(w.prefs.touch?15:7,r.width()/3)?Action::Trim:Action::Move;
        }
    }else if(!velocities && !remove && tool==Draw){
        int tick=(pos.x()-g.x())*64/g.width()/step*step*Step;
        n={w.song.nextId,tick,std::min(length*Step,ClipTicks-tick),pitch,velocity};
        action=Action::Draw;
    }else{selected=-1;w.sync();return;}
    drag=Drag{action,clip,clip,w.track,w.slot,w.song.nextId,n,pos};
    if(action==Action::Draw||action==Action::Copy)drag->draft.notes.push_back(n);
    selected=n.id;
    if(action!=Action::Erase&&action!=Action::Velocity)w.preview(n.pitch,n.velocity);
    mouseMoveEvent(e);
}
void Roll::mouseReleaseEvent(QMouseEvent* e){
    seeking=false;
    if(keys.pointer){keySource(keys.pointer,0,PointerKey,0);return;}
    if(keyScroll){
        mouseMoveEvent(e);
        int y=keyScroll->pressY;keyScroll.reset();
        if(std::abs(e->position().y()-y)<9)w.preview(pitchAt({0,y}),velocity);
        return;
    }
    if(sourcePreview>0){
        auto end=sourcePreview;sourcePreview=-1;
        w.edit([&]{w.song.tracks[w.track].placements[w.slot].source=end;});
        return;
    }
    if(!drag)return;
    mouseMoveEvent(e);
    auto d=std::move(*drag);drag.reset();
    if(d.track!=w.track || d.slot!=w.slot || d.nextId!=w.song.nextId || d.original!=w.clip()){
        w.sync();return;
    }
    bool copy=d.action==Action::Copy;
    for(auto& n:d.draft.notes)if(n.id==selected){
        if(copy && n.tick==d.anchor.tick && n.pitch==d.anchor.pitch){w.sync();return;}
        velocity=n.velocity;length=n.length/Step;break;
    }
    w.edit([&]{
        if(copy||d.action==Action::Draw)++w.song.nextId;
        w.clip()=std::move(d.draft);
    });
    updatePointer(e->position().toPoint());
}
void Roll::wheelEvent(QWheelEvent* e){
    if(drag||keyScroll)return;
    auto& pitch=bases[w.track];pitch=std::clamp(pitch+(e->angleDelta().y()>0?3:-3),24,96-rows);
    update();e->accept();
}
}
