// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "group_paint.hpp"
#include "channels.hpp"
#include <QMouseEvent>
#include <QApplication>
#include <QTouchEvent>
#include <QLineF>
#include <QHelpEvent>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <QKeyEvent>
#include <cmath>
#include <memory>
#include <numeric>

namespace ui {
namespace {
QString durationText(int ticks){
    const int divisor=std::gcd(ticks,4*PPQ);
    if(4*PPQ/divisor<=128)return QString("%1/%2").arg(ticks/divisor).arg(4*PPQ/divisor);
    return QString("%1 ticks").arg(ticks);
}
QString instrumentLabel(const Roll& r,int pitch){
    return hasForgeMap(r.w.song.tracks[r.w.track].ay) && drumNamesVisible(r)?forgeKeyName(pitch):QString();
}
int resizeGrip(const Window& w,int width){
    return width<3?0:std::max(1,std::min(w.prefs.touch?15:7,width/3));
}
}
int Roll::snapTicks(int local) const {
    const auto& sig=w.song.meter.at(passage().origin+local);
    switch(w.gridSnap->currentIndex()){
    case 1:return PPQ/2;
    case 2:return PPQ;
    case 3:return PPQ*2;
    case 4:return PPQ*4;
    case 5:return sig.beatTicks();
    case 6:return sig.barTicks();
    case 7:return PPQ/8;
    case 8:return PPQ/16;
    case 9:return PPQ/32;
    case 10:return 1;
    default:return Step;
    }
}
int Roll::noteTickAt(int x,bool freeTime) const {
    const auto g=gridRect();
    const auto px=int64_t(std::clamp(x-g.left(),0,g.width()-1));
    const int local=page.first+int(((px+1)*spanTicks()-1)/g.width());
    const int unit=freeTime?1:snapTicks(local);
    if(unit==1)return std::min(page.end()-1,page.first+int(std::lround(double(px)*spanTicks()/g.width())));
    int origin=0;
    if(w.gridSnap->currentIndex()==5 || w.gridSnap->currentIndex()==6){
        const int base=passage().origin;
        origin=w.song.meter.at(base+local).tick-base;
    }
    return std::max(0,origin+(local-origin)/unit*unit);
}
Scale Roll::scale() const {
    // A mapped percussion key is a voice ID, not a melodic suggestion.
    if(drumMap(w.song,w.track))return {0,0,false};
    const auto& binding=w.song.tracks[w.track].ay.binding;
    return {w.song.scaleRoot,w.song.scaleMode,w.song.scaleSnap,
            binding?binding->firstKey:-1,binding?binding->lastKey:-1};
}
void Roll::fitPitchRange(int track,int slot,bool reset){
    // A Lead chosen for channel 1 is still a pitched instrument. Base the
    // initial octave on the source, not on the old fixed three-channel layout.
    const auto& channel=w.song.tracks[track];
    int& base=bases[track];
    if(reset){
        int centre=hasForgeMap(channel.ay)?42:61;
        if(!channel.ay.binding && !channel.external.binding && !w.song.rack.instruments[track].enabled && !w.song.rack.instruments[track].midiPort){
            if(channel.sample.data)centre=channel.sample.rootKey;
            else if(channel.source(track)==0)centre=37;
            else if(channel.source(track)==1)centre=41;
        }
        base=std::clamp(centre-rows/2,LowestKey,HighestKey+1-rows);
    }
    const auto& notes=channel.clips[slot].notes;
    if(notes.empty())return;
    int lo=HighestKey+1,hi=LowestKey-1;
    for(const auto& note:notes){
        lo=std::min(lo,note.pitch);hi=std::max(hi,note.pitch);
    }
    if(hi-lo<rows)base=std::clamp(base,hi-rows+1,lo);
    else if(hi<base || lo>=base+rows)base=std::clamp(notes.front().pitch-rows/2,LowestKey,HighestKey+1-rows);
}
QString Roll::hoverText(QPoint pos) const {
    auto g=gridRect();
    if(pos.x()<g.left()){
        if(pos.y()<g.top())return w.prefs.audition?"Disable note preview":"Enable note preview";
        if(pos.y()>g.bottom())return (velocityLane?"Collapse ":"Expand ")+laneTitle()+" · View for other lanes";
        const int pitch=pitchAt(pos);
        const auto name=instrumentLabel(*this,pitch);
        return name.isEmpty()?pitchName(pitch):name+" · "+pitchName(pitch);
    }
    if(pos.y()<g.top()){
        const auto placement=w.song.tracks[w.track].placements[w.slot];
        const int edge=xAt(placement.source);
        if(std::abs(pos.x()-edge)<11 && placement.source<placement.length && placement.source<ClipTicks)
            return fullLength?"Double-click the end marker to fit one pass":"Double-click the end marker to see the full source";
        return "Click to seek · Right-click to set the repeat length";
    }
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(auto h=hitSlide(pos)){
        const auto& n=w.clip().notes[h->note];const auto& target=n.slides[h->index];
        return QString("Slide to %1 · Group %2 · %3").arg(target.pitch<0?"Hold":pitchName(target.pitch)).arg(n.colorGroup+1).arg(durationText(target.length));
    }
#endif
    const int index=hit(pos,pos.y()>g.bottom());
    if(index<0)return {};
    const auto& n=w.clip().notes[index];
    const auto voice=instrumentLabel(*this,n.pitch);
    const auto address=pitchName(n.pitch);
    const auto name=(n.slideNote?"Slide to ":"")+(voice.isEmpty()?address:voice+" · "+address)+QString(" · Group %1").arg(n.colorGroup+1);
    const auto level=n.slideNote?"Target level":"Velocity";
    if(pos.y()>g.bottom())return name+" · "+(lane==NoteLane::Velocity?QString(level):laneTitle())+" "+laneText(n)+
        (lane==NoteLane::Velocity?"":" · Shift-drag for single steps");
    const auto amount=n.slideNote && !slideCapabilities(w.song,w.track).volume?
        QString("Pitch only"):QString("%1 %2").arg(level).arg(n.velocity);
    return name+QString(" · Length %1 · %2").arg(durationText(n.length)).arg(amount);
}
void Roll::drawEditHint(QPainter& painter) const {
    if(!drag||drag->action==Action::Erase)return;
    for(const auto& n:drag->draft.notes)if(n.id==selected){
        QRect anchor=noteRect(n);
        QString hint;
#ifdef AYAORI_HAS_NOTE_SLIDES
        if(drag->action==Action::Slide && activeSlide>=0 && activeSlide<int(n.slides.size())){
            const auto& target=n.slides[activeSlide];
            anchor=slideRect(n,activeSlide);
            hint=QString("%1  ·  %2").arg(target.pitch<0?"Hold":pitchName(target.pitch)).arg(durationText(target.length));
        }else
#endif
        if(drag->action==Action::Velocity){
            anchor.moveTop(laneY(n));
            hint=pitchName(n.pitch)+" · "+(n.slideNote && lane==NoteLane::Velocity?"Target level":laneTitle())+" "+laneText(n);
        }else hint=QString("%1  ·  %2").arg(pitchName(n.pitch)).arg(durationText(n.length));
        hint+=QString(" · Group %1").arg(n.colorGroup+1);
        const auto font=type(12,true);
        const int tooltipWidth=QFontMetrics(font).horizontalAdvance(hint)+14;
        const int x=std::clamp(anchor.left(),0,std::max(0,width()-tooltipWidth-1));
        const int y=std::clamp(anchor.top()-26,2,std::max(2,height()-24));
        painter.save();
        painter.setBrush(seam);painter.setPen(grid);
        painter.drawRoundedRect(QRect(x,y,tooltipWidth,22),3,3);
        text(painter,QRect(x,y,tooltipWidth,22),hint,ink,12,true,Qt::AlignCenter);
        painter.restore();
        return;
    }
}
int Roll::localTime() const {
    const auto& t=w.song.tracks[w.track];
    int tick=w.tick();
    // The full-song ruler above the roll is absolute. Never draw the
    // playhead at the same local beat of a different linked occurrence.
    if(w.mode==View::Piano){
        const auto pass=passage();
        return tick>=pass.first && tick<pass.end?tick-pass.origin:-1;
    }
    if(tick<t.visibleStart(w.slot) || tick>=t.end(w.slot))return -1;
    return (tick-t.start(w.slot))%t.placements[w.slot].source;
}
int Roll::cellAt(int x) const{
    // Match the exact pixel edges used by noteRect, even when the available
    // width isn't an integer multiple of the number of sixteenths.
    const auto g=gridRect();
    const auto pixel=int64_t(std::clamp(x-g.left(),0,g.width()-1))+1;
    return int((int64_t(page.first)*g.width()+pixel*spanTicks()-1)/(int64_t(Step)*g.width()));
}
int Roll::sourceAt(QPoint p) const {
    auto g=gridRect();
    return std::max(Step,page.tick(p.x()-g.x(),g.width()));
}
QRect Roll::gridRect() const{
    const int standardWidth=w.prefs.touch?90:width()<840?60:82;
    const int left=hasForgeMap(w.song.tracks[w.track].ay) && drumNamesVisible(*this)?
        std::max(standardWidth,width()<840?108:138):standardWidth;
    const int top=w.prefs.touch?48:31;
    const int normal=std::clamp(height()/5,42,128);
    const int expanded=std::min({height()*2/5,256,height()-top-94});
    const int laneHeight=velocityLane?(tallLane?std::max(normal,expanded):normal):20;
    return {left,top,width()-left,height()-top-laneHeight-3};
}
QRect Roll::noteRect(const Note& n) const{
    auto g=gridRect();
    int r=bases[w.track]+rows-1-n.pitch;
    int x=xAt(n.tick);
    int y=g.y()+g.height()*r/rows;
    return {x,y,std::max(1,xAt(n.tick+n.length)-x),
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
    const auto guide=scale();
    const bool drums=drumMap(w.song,w.track);
    const bool light=deck.lightness()>127;
    for(int i=0;i<rows;i++){
        int pitch=lowPitch+i;
        auto y=noteRect({0,page.first,spanTicks(),pitch,0});
        bool black=0x54a&(1<<(pitch%12));
        const bool tonic=guide.tonic(pitch),inKey=guide.contains(pitch);
        const bool shaded=guide.mode?!inKey:black;
        const auto shade=light?(shaded?bed:floorInk):(shaded?floorInk:deck);
        p.fillRect(y,shade);
        if(tonic){
            auto accent=amber;accent.setAlpha(32);p.fillRect(y,accent);
        }
        auto key=QRect(0,y.top(),g.x()-1,y.height());
        // The key bed remains a piano: an ebony key is dark even on ivory.
        p.fillRect(key,light?(black?QColor("#dce0e5"):QColor("#f8f9fa"))
                             :(black?QColor("#949aa4"):QColor("#b0b4bc")));
        const auto voice=instrumentLabel(*this,pitch);
        // Keep the black/white edge and live typing legend, but never draw
        // a dark instrument label across a dark piano key.
        if(black)p.fillRect(0,key.y(),voice.isEmpty()?key.width()*3/5:22,key.height(),light?QColor("#333b47"):deck);
        if(guide.mode){
            if(tonic)p.fillRect(key,amber);
            else if(!inKey)p.fillRect(key,QColor(11,14,18,102));
            else p.fillRect(key.right()-2,key.y(),3,key.height(),color);
        }
        if(armed())paintLiveKey(p,key,pitch,black);
        const bool lit=(guide.mode && tonic) || (armed() && keys.owners[pitch]);
        const QColor keyInk=lit?palette().highlightedText().color():groupInk;
        if(!black||i==0)line(p,0,key.bottom(),key.right(),key.bottom(),light?grid:bed);
        if(!voice.isEmpty()){
            const QRect label=key.adjusted(24,0,-4,0);
            const int size=std::clamp(key.height()-1,7,11);
            const auto clipped=QFontMetrics(type(size,true)).elidedText(voice,Qt::ElideRight,label.width());
            p.save();p.setClipRect(label,Qt::IntersectClip);
            text(p,label,clipped,keyInk,size,true,Qt::AlignLeft|Qt::AlignVCenter);p.restore();
        }else if(drums && !hasForgeMap(w.song.tracks[w.track].ay) && (pitch==36 || pitch==38 || pitch==42)){
            const char* label=pitch==36?"Kick":pitch==38?"Snare":"Hat";
            const auto body=key.adjusted(0,0,-5,0);
            text(p,body,QString::fromLatin1(label),keyInk,std::min(11,y.height()+1),true,Qt::AlignRight|Qt::AlignVCenter);
        }else if(tonic || pitch%12==0){
            line(p,g.x(),y.bottom(),g.right(),y.bottom(),slab);
            text(p,key.adjusted(0,0,-6,0),pitchName(pitch),keyInk,std::min(12,y.height()+1),true,Qt::AlignRight|Qt::AlignVCenter);
        }
    }
    p.fillRect(0,0,g.x()-1,g.y(),deck);
    glyph(p,G::Sound,QRectF(w.prefs.touch?13:7,(g.y()-18)/2,18,18),w.prefs.audition?amber:low);
    const auto pass=passage();
    ruler(p,QRect(g.x(),0,g.width(),g.y()),pass.origin+page.first,spanTicks(),w.song.meter);
    p.fillRect(0,velY,g.x()-1,velHeight,deck);
    p.fillRect(g.x(),velY,g.width(),velHeight,bed);
    text(p,QRect(5,velY,g.x()-20,19),laneTitle(g.x()<80),dim,11,true);
    p.setBrush(dim);p.setPen(Qt::NoPen);
    int vx=g.x()-11,vy=velY+9;
    if(velocityLane)p.drawPolygon(QPolygon{{vx-4,vy-2},{vx+4,vy-2},{vx,vy+2}});
    else p.drawPolygon(QPolygon{{vx-4,vy+2},{vx+4,vy+2},{vx,vy-2}});
    eachGridMark(w.song.meter,pass.origin+page.first,spanTicks(),g.width(),[&](int tick,const Signature&,int){
        const int local=tick-pass.origin;
        auto pos=w.song.meter.position(tick);
        const int unit=snapTicks(local);
        if(w.gridSnap->currentIndex()==6 && (pos.beat!=1 || pos.part))return;
        if(w.gridSnap->currentIndex()==5 && pos.part)return;
        if(w.gridSnap->currentIndex()!=5 && unit>Step && local%unit && (pos.beat!=1 || pos.part))return;
        const int x=xAt(local);
        QColor c=pos.part?QColor("#2b2e34"):pos.beat==1?QColor("#545963"):grid;
        if(light){
            c=!pos.part && pos.beat==1?seam:grid;
            if(pos.part)c.setAlpha(96);
        }
        line(p,x,g.y(),x,g.bottom(),c);if(velocityLane)line(p,x,velY,x,height(),c);
    });
    const int subdivision=snapTicks(page.first);
    if(subdivision>1 && subdivision<Step && double(g.width())*subdivision/spanTicks()>=5){
        auto faint=grid;faint.setAlpha(96);
        for(int tick=(page.first+subdivision-1)/subdivision*subdivision;tick<page.end();tick+=subdivision)
            if(tick%Step)line(p,xAt(tick),g.top(),xAt(tick),g.bottom(),faint);
    }
    p.save();p.setClipRect(g);
    if(ghost)for(const auto& hint:guides){
        // Keep the fill in the background. A contrasting outline, no grab
        // strips or velocity stems, distinguishes the reference performance.
        QRect r=noteRect({0,hint.tick,hint.length,hint.pitch,0}).adjusted(1,1,-1,-1);
        if(r.isEmpty())continue;
        auto c=trackColor[hint.track];
        c.setAlpha(32);p.fillRect(r,c);
        c.setAlpha(190);p.setPen(c);p.setBrush(Qt::NoBrush);
        p.drawRect(r.adjusted(0,0,-1,-1));
    }
    for(auto& n:display.notes){
        auto raw=noteRect(n);
        if(!raw.intersects(g))continue;
        // Clip huge off-page coordinates before passing them to the rasterizer.
        auto body=raw.intersected(g.adjusted(-8,0,8,0));
        if(body.width()>3 && body.height()>3)body.adjust(1,1,-1,-1);
        const auto voice=instrumentLabel(*this,n.pitch);
        paintGroupNote(p,body,n.colorGroup,voice.isEmpty()?pitchName(n.pitch):voice,n.slideNote,highlighted(n) && activeSlide<0);
    }
    #ifdef AYAORI_HAS_NOTE_SLIDES
    paintSlides(p,display);
    #endif
    if(marquee){
        const auto bounds=marquee->area().intersected(g);
        QColor tint=amber;tint.setAlpha(28);
        p.fillRect(bounds,tint);p.setBrush(Qt::NoBrush);
        p.setPen(QPen(amber,1,Qt::DashLine));
        p.drawRect(bounds.adjusted(0,0,-1,-1));
    }
    p.restore();
    p.save();p.setClipRect(QRect(g.left(),0,g.width(),height()));
    if(velocityLane && lane!=NoteLane::Velocity){
        const auto zero=laneY(Note{});
        line(p,g.left(),zero,g.right(),zero,low);
    }
    if(velocityLane)for(auto& n:display.notes){
        if(n.tick<page.first || n.tick>=page.end())continue;
        int x=noteRect(n).x()+3;
        int y=laneY(n);
        if(n.slideNote && lane==NoteLane::Velocity && !slideCapabilities(w.song,w.track).volume)continue;
        auto c=noteGroupColor(n.colorGroup);
        p.setPen(c);p.drawLine(x,y,x,lane==NoteLane::Velocity?height()-2:laneY(Note{}));p.setBrush(c);
        if(highlighted(n))p.setPen(ink);
        p.drawEllipse(QPoint(x,y),3,3);
    }
    auto placement=w.song.tracks[w.track].placements[w.slot];
    int end=sourcePreview>0?sourcePreview:placement.source;
    const int x=xAt(end);
    auto boundary=[&](int tick){return std::clamp(xAt(tick),g.x(),width());};
    if(pass.first>pass.origin)
        p.fillRect(g.x(),0,boundary(pass.first-pass.origin)-g.x(),height(),QColor(12,14,18,139));
    if(pass.placed() && pass.end-pass.origin<end){
        const int stop=boundary(pass.end-pass.origin);
        p.fillRect(stop,0,boundary(end)-stop,height(),QColor(12,14,18,139));
    }
    if(end<page.end()){
        const bool growing=placement.source==placement.length && sourcePreview<0;
        p.fillRect(boundary(end),0,width()-boundary(end),height(),QColor(12,14,18,growing?35:161));
    }
    if(end>=page.first && end<=page.end()){
        line(p,x,0,x,height(),amber);
        p.setBrush(amber);p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygon{{x-12,2},{x-1,2},{x-1,14}});
    }
    cursorLine(p,QRect(g.x(),0,g.width(),height()),page.first,spanTicks(),localTime());
    p.restore();
    drawEditHint(p);
}
void Roll::changeTool(Tool next){
    cancel();tool=next;
    if(tool==Glide)w.status->setText("Draw silent targets for held notes in the same group. Alt-drag for one selected voice.");
    w.sync();setFocus();updatePointer(mapFromGlobal(QCursor::pos()),QApplication::keyboardModifiers());
}
void Roll::updateThumbnail() const{
    // QWidget::update coalesces all movement before the next paint. Touch
    // only this source's visible repeats, never recompute the render plan.
    if(!drag || !w.arrange->isVisible())return;
    const auto area=w.arrange->cell(drag->track,drag->slot).intersected(w.arrange->rect());
    if(!area.isEmpty())w.arrange->update(area);
}
void Roll::cancel(){
    cancelHand();
    if(keys.pointer)keySource(keys.pointer,0,PointerKey,0);
    if(keys.preview){
        ++keys.serial;
        keySource(keys.preview,0,PreviewKey,0);
    }
    w.sound.stopAudition();
    updateThumbnail();
    if(drag && drag->action==Action::Copy)selected=drag->copyOrigin;
    marquee.reset();drag.reset();keyScroll.reset();pinch.reset();finger=false;
    seeking=false;sourcePreview=-1;unsetCursor();update();
}
int Roll::pitchAt(QPoint p) const {
    auto g=gridRect();
    return std::clamp(bases[w.track]+rows-1-int(std::floor(((p.y()-g.y()+1)*rows-1)/double(g.height()))),LowestKey,HighestKey);
}
int Roll::hit(QPoint p,bool velocities)const {
    if(velocities && !velocityLane)return -1;
    const auto& notes=w.clip().notes;
    int best=-1;
    double score=1e6;
    for(int i=int(notes.size())-1;i>=0;--i){
        auto r=noteRect(notes[i]);
        if(!velocities){
            if(r.contains(p)){
                if(notes[i].colorGroup==colorGroup)return i;
                if(best<0)best=i;
            }
            continue;
        }
        if(notes[i].slideNote && lane==NoteLane::Velocity && !slideCapabilities(w.song,w.track).volume)continue;
        int dx=std::abs(p.x()-r.x()-3);
        if(dx>(w.prefs.touch?14:9))continue;
        int y=laneY(notes[i]);
        double d=dx*40+std::abs(p.y()-y)-(notes[i].id==selected?.25:0.);
        if(d<score){score=d;best=i;}
    }
    return best;
}
void Roll::updatePointer(QPoint pos,Qt::KeyboardModifiers modifiers){
    const auto g=gridRect();
    auto shape=Qt::ArrowCursor;
    if(sourcePreview>0)shape=Qt::SizeHorCursor;
    else if(marquee)shape=Qt::ArrowCursor;
    else if(drag){
        // A selection press is not a drag. Once movement starts, the
        // captured operation takes precedence over every crossed handle.
        const bool moving=(pos-drag->press).manhattanLength()>=QApplication::startDragDistance()
            || cursor().shape()==Qt::ClosedHandCursor || cursor().shape()==Qt::DragCopyCursor;
        switch(drag->action){
        case Action::Trim:shape=Qt::SizeHorCursor;break;
        case Action::Velocity:shape=Qt::SizeVerCursor;break;
        case Action::Move:if(moving)shape=Qt::ClosedHandCursor;break;
        case Action::Copy:if(moving)shape=Qt::DragCopyCursor;break;
#ifdef AYAORI_HAS_NOTE_SLIDES
        case Action::Slide:
            if(moving && drag->slideOp==Drag::Move)shape=Qt::ClosedHandCursor;
            if(drag->slideOp==Drag::Resize)shape=Qt::SizeHorCursor;
            break;
#endif
        default:break;
        }
    }else if(!rect().contains(pos) || seeking || keyScroll || keys.pointer){
        unsetCursor();return;
    }else if(pos.y()<g.top() && pos.x()>=g.left()){
        const auto source=w.song.tracks[w.track].placements[w.slot].source;
        const int edge=xAt(source);
        if(std::abs(pos.x()-edge)<11)shape=Qt::SizeHorCursor;
    }else if(g.contains(pos) && tool!=Erase){
#ifdef AYAORI_HAS_NOTE_SLIDES
        if(auto s=hitSlide(pos)){
            if(s->edge)shape=Qt::SizeHorCursor;
        }else
#endif
        if(int i=hit(pos);i>=0){
            auto r=noteRect(w.clip().notes[i]);
            if(!(modifiers&(Qt::ControlModifier|Qt::ShiftModifier)) &&
               r.right()-pos.x()<resizeGrip(w,r.width()))
                shape=Qt::SizeHorCursor;
        }
    }else if(pos.y()>g.bottom() && pos.x()>=g.x() && hit(pos,true)>=0)shape=Qt::SizeVerCursor;
    if(cursor().shape()!=shape)setCursor(shape);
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
    if(selected>=0)w.edit([&]{std::erase_if(w.clip().notes,[this](const auto& n){return chosen(n.id);});});
}
void Roll::copySelected(bool cut){
    // Legacy attached slides copy with their owner; independent slide notes copy as silent rows.
    if(activeSlide>=0){w.status->setText("Select the held note to copy it with all its slides.");return;}
    const auto source=chosenNotes();
    if(source.empty())return;
    copied=source;
    if(cut)removeSelected();
}
void Roll::paste(){
    if(copied.empty() || gesture())return;
    const int unit=snapTicks(std::max(0,localTime()));
    const auto pass=passage();
    const int first=std::max((page.first+unit-1)/unit*unit,pass.first-pass.origin);
    const int at=localTime();
    insertNotes(copied,(at>=first && at<page.end())?std::max(first,at/unit*unit):first);
}
void Roll::changeSelected(int deltaTick,int deltaPitch){
    if(gesture())return;
    if(selectionIds.size()>1 && selectionIds.contains(selected) && activeSlide<0){
        auto next=w.clip();
        int tail=0,first=MaxSongTicks;
        for(auto& n:next.notes)if(chosen(n.id)){
            if(n.tick+deltaTick<0 || n.tick+n.length+deltaTick>MaxSongTicks)return;
            n.tick+=deltaTick;
            if(deltaPitch){
                const int nextPitch=scale().nudge(n.pitch,deltaPitch);
                if(scale().command(nextPitch)!=scale().command(n.pitch)){
                    w.status->setText("This move crosses the instrument's command keys.");
                    return;
                }
                n.pitch=nextPitch;
            }
            tail=std::max(tail,n.tick+n.length);
            first=std::min(first,n.tick);
        }
        auto before=std::make_unique<Song>(w.song);
        if(deltaTick && !extendThrough(tail))return;
        w.clip()=std::move(next);
        if(w.commit(*before) && deltaTick)revealTime(first);
        return;
    }
    for(auto& n:w.clip().notes)if(n.id==selected){
        auto next=n;
#ifdef AYAORI_HAS_NOTE_SLIDES
        if(activeSlide>=0 && activeSlide<int(n.slides.size())){
            auto& g=next.slides[activeSlide];
            int lo=activeSlide?next.slides[activeSlide-1].offset+next.slides[activeSlide-1].length:0;
            int hi=activeSlide+1<int(next.slides.size())?next.slides[activeSlide+1].offset:next.length;
            g.offset=std::clamp(g.offset+deltaTick,lo,hi-g.length);
            if(deltaPitch)g.pitch=scale().nudge(pitchAt(slideRect(n,activeSlide).center()),deltaPitch);
            w.edit([&]{n=next;});return;
        }
#endif
        next.tick=std::clamp(n.tick+deltaTick,0,MaxSongTicks-n.length);
        next.pitch=scale().nudge(n.pitch,deltaPitch);
        const bool moved=next.tick!=n.tick;
        Song before=w.song;
        if(moved && !extendThrough(next.tick+next.length))return;
        n=next;
        if(!w.commit(before))return;
        if(moved)revealTime(next.tick);
        if(deltaPitch){
            auto& base=bases[w.track];
            base=std::clamp(base,next.pitch-rows+1,next.pitch);
            if(!next.slideNote)w.preview(next.pitch,next.velocity);
        }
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
    case Qt::Key_PageUp:if(!gesture())pan(page.first-page.length);break;
    case Qt::Key_PageDown:if(!gesture())pan(page.end());break;
    case Qt::Key_V:changeTool(Select);break;
    case Qt::Key_B:changeTool(Draw);break;
    case Qt::Key_E:changeTool(Erase);break;
    case Qt::Key_Up:changeSelected(0,pitch);break;
    case Qt::Key_Down:changeSelected(0,-pitch);break;
    case Qt::Key_Left:changeSelected(-snapTicks(std::max(0,localTime())),0);break;
    case Qt::Key_Right:changeSelected(snapTicks(std::max(0,localTime())),0);break;
    default:QWidget::keyPressEvent(e);
    }
}
bool Roll::event(QEvent* e){
    if(panEvent(e,gesture()))return true;
    if(hand)return QWidget::event(e);
    const auto kind=e->type();
    if(kind==QEvent::ToolTip){
        auto* help=static_cast<QHelpEvent*>(e);
        auto hint=drag||marquee?QString():hoverText(help->pos());
        if(hint.isEmpty()){QToolTip::hideText();e->ignore();}
        else QToolTip::showText(help->globalPos(),hint,this);
        return true;
    }
    if(kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate || kind==QEvent::Hide || kind==QEvent::UngrabMouse){
        cancel();
        if(armed())releaseKeys();
    }
    if(kind==QEvent::Leave || kind==QEvent::FocusOut || kind==QEvent::Hide || kind==QEvent::WindowDeactivate){
        QToolTip::hideText();
        if(kind!=QEvent::Leave || (!drag && sourcePreview<0))unsetCursor();
    }
    if(kind==QEvent::Enter)updatePointer(static_cast<QEnterEvent*>(e)->position().toPoint(),QApplication::keyboardModifiers());
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
    if(kind==QEvent::DevicePixelRatioChange){
        if(underMouse() || drag || sourcePreview>0)updatePointer(mapFromGlobal(QCursor::pos()),QApplication::keyboardModifiers());
        else unsetCursor();
    }
#endif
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
            base=std::clamp(int(std::lround(pinch->anchorPitch-rows*(1.-y))),LowestKey,HighestKey+1-rows);
            for(auto& low:bases)low=std::clamp(low,LowestKey,HighestKey+1-rows);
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
    if(keys.pointer) {
        keySource(keys.pointer,pos.x()<g.x() && pos.y()>=g.y() && pos.y()<=g.bottom()?pitchAt(pos):0,PointerKey,velocity);
        return;
    }
    if(keyScroll){
        int dy=int(std::lround((pos.y()-keyScroll->pressY)*double(rows)/g.height()));
        bases[w.track]=std::clamp(keyScroll->base+dy,LowestKey,HighestKey+1-rows);
        update();return;
    }
    if(sourcePreview>0){sourcePreview=sourceAt(pos);updatePointer(pos,e->modifiers());update();return;}
    updatePointer(pos,e->modifiers());
    if(seeking && e->buttons().testFlag(Qt::LeftButton)){
        auto x=std::clamp(e->position().x()-g.x(),0.,double(g.width()));
        const auto pass=passage();
        int local=page.first+int(std::lround(x*spanTicks()/g.width()));
        const int aligned=(local+Step/2)/Step*Step;
        if(std::abs(x-(xAt(aligned)-g.left()))<1.)local=aligned;
        if(pass.placed())w.seek(std::clamp(pass.origin+local,pass.first,pass.end-1));
        return;
    }
    if(marquee){marquee->last=pos;update();return;}
    if(!drag)return;
    auto& d=*drag;
    const int unit=e->modifiers().testFlag(Qt::AltModifier)?1:snapTicks(d.anchor.tick);
    const double motion=(pos.x()-d.press.x())*double(spanTicks())/g.width()+page.first-d.pageOnPress;
    int dx=int(std::lround(motion/unit))*unit;
    // Do not turn normal click jitter into a free-time move or trim.
    if(d.pageOnPress==page.first && std::abs(pos.x()-d.press.x())<2)dx=0;
    auto& notes=d.draft.notes;
    if(d.action==Action::Erase){
        // Mouse events may skip entire short notes. Intersect the actual
        // segment traversed, never its bounding box (that erases diagonals).
        const QLineF segment(d.last,pos);
        const auto removed=std::erase_if(notes,[&](const Note& n){
            const auto body=noteRect(n);
            if(body.contains(pos)||body.contains(d.last))return true;
            const auto a=body.topLeft(),b=body.topRight(),c=body.bottomRight(),z=body.bottomLeft();
            for(auto side:{QLineF(a,b),QLineF(b,c),QLineF(c,z),QLineF(z,a)})
                if(segment.intersects(side)==QLineF::BoundedIntersection)return true;
            return false;
        });
        if(removed)updateThumbnail();
        d.last=pos;update();return;
    }
    d.last=pos;
    auto it=std::find_if(notes.begin(),notes.end(),[this](const auto& n){return n.id==selected;});
    if(it==notes.end())return;
    auto& n=*it;
    switch(d.action){
    case Action::Move:case Action::Copy:{
        auto newPitch=scale().drag(d.anchor.pitch,pitchAt(pos)-pitchAt(d.press));
        int left=-d.anchor.tick,right=std::max(0,std::min(page.end()-1,MaxSongTicks-d.anchor.length)-d.anchor.tick);
        int low=LowestKey-d.anchor.pitch,high=HighestKey-d.anchor.pitch;
        for(auto member:d.linked){
            const auto& base=d.original.notes[member.from];
            left=std::max(left,-base.tick);
            right=std::min(right,MaxSongTicks-base.tick-base.length);
            low=std::max(low,LowestKey-base.pitch);
            high=std::min(high,HighestKey-base.pitch);
        }
        dx=std::clamp(dx,left,right);
        const int dy=std::clamp(newPitch-d.anchor.pitch,low,high);
        n.tick=d.anchor.tick+dx;
        newPitch=d.anchor.pitch+dy;
        for(auto member:d.linked){
            const auto& base=d.original.notes[member.from];
            notes[member.to].tick=base.tick+dx;
            notes[member.to].pitch=base.pitch+dy;
        }
        if(n.pitch!=newPitch){n.pitch=newPitch;if(!n.slideNote)w.preview(n.pitch,n.velocity);}
        break;
    }
    case Action::Trim:{
        int minLength=std::min({Step,unit,d.anchor.length});
#ifdef AYAORI_HAS_NOTE_SLIDES
        if(!n.slides.empty())minLength=n.slides.back().offset+n.slides.back().length;
#endif
        n.length=std::clamp(d.anchor.length+dx,minLength,MaxSongTicks-d.anchor.tick);break;
    }
    case Action::Draw:{
        const int pitch=scale().nearest(pitchAt(pos));
        if(pitch!=n.pitch){n.pitch=pitch;if(!n.slideNote)w.preview(n.pitch,n.velocity);}
        if(std::abs(pos.x()-d.press.x())>4 || d.pageOnPress!=page.first){
            int end=unit*int(std::lround((page.first+(pos.x()-g.x())*double(spanTicks())/g.width())/unit));
            const int minimum=std::min({unit,Step,MaxSongTicks-n.tick});
            n.length=std::clamp(end-n.tick,minimum,std::max(minimum,std::min(page.end(),MaxSongTicks)-n.tick));
        }else n.length=d.anchor.length;
        break;
    }
    case Action::Velocity:{
        editLane(n,pos,e->modifiers());
        break;
    }
    case Action::Slide:
#ifdef AYAORI_HAS_NOTE_SLIDES
        updateSlide(pos);update();return;
#endif
        break;
    case Action::Erase:break;
    }
    if(d.action!=Action::Velocity)updateThumbnail();
    update();
}
void Roll::mousePressEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton && e->button()!=Qt::RightButton)return;
    const bool secondary=e->button()==Qt::RightButton;
    if(secondary && tool==Select)return;
    QToolTip::hideText();setFocus();cancel();
    auto g=gridRect();auto pos=e->position().toPoint();
    if(secondary && (pos.x()<g.x() || pos.y()>g.bottom()))return;
    if(pos.y()<g.y() && pos.x()<g.x()){
        auto options=w.prefs;options.audition=!options.audition;
        if(writePreferences(w.settingsPath,options)){w.prefs=options;update();}
        return;
    }
    auto& placement=w.song.tracks[w.track].placements[w.slot];
    int edge=xAt(placement.source);
    if(pos.y()<g.y() && pos.x()>=g.x() && (e->button()==Qt::RightButton || std::abs(pos.x()-edge)<11)){
        sourcePreview=e->button()==Qt::RightButton?sourceAt(pos):placement.source;
        updatePointer(pos,e->modifiers());update();return;
    }
    seeking=pos.y()<g.y() && pos.x()>=g.x();
    if(seeking){mouseMoveEvent(e);return;}
    bool velocities=pos.y()>g.bottom();
    int pitch=pitchAt(pos);
    if(pos.x()<g.x()){
        if(velocities && e->button()==Qt::LeftButton){
            velocityLane=!velocityLane;update();return;
        }
        if(!velocities && armed() && e->button()==Qt::LeftButton)
            keySource(keys.pointer,pitch,PointerKey,velocity);
        else if(!velocities && w.prefs.touch && e->button()==Qt::LeftButton)
            keyScroll=Scroll{pos.y(),bases[w.track]};
        else if(!velocities)w.preview(pitch,velocity);
        return;
    }
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(!velocities && canGlide() && (hitSlide(pos) || (tool==Glide && e->modifiers().testFlag(Qt::AltModifier))) &&
       startSlide(pos,e->button()==Qt::RightButton||tool==Erase)){
        updatePointer(pos,e->modifiers());return;
    }
#endif
    activeSlide=-1;
    bool remove=e->button()==Qt::RightButton || tool==Erase;
    int i=hit(pos,velocities);
    auto& clip=w.clip();auto& notes=clip.notes;
    // A target may share a pitch with its sounding voice, for instance
    // when it is only changing the level or stereo position.
    if(i>=0 && !velocities && !remove && tool==Glide && canGlide() &&
       (!notes[i].slideNote || notes[i].colorGroup!=colorGroup) &&
       !(e->modifiers()&(Qt::ControlModifier|Qt::ShiftModifier|Qt::AltModifier)))i=-1;
    Note n{};
    Action action;
    if(i>=0){
        n=notes[i];
        if(velocities)action=Action::Velocity;
        else if(remove)action=Action::Erase;
        else if(e->modifiers()&(Qt::ControlModifier|Qt::ShiftModifier)){action=Action::Copy;n.id=w.song.nextId;}
        else {
            auto r=noteRect(n);
            action=r.right()-pos.x()<resizeGrip(w,r.width())?Action::Trim:Action::Move;
        }
    }else if(!velocities && !remove && (tool==Select ||
              (tool==Draw && e->modifiers().testFlag(Qt::ControlModifier)))){
        marquee=Marquee{pos,pos,e->modifiers().testFlag(Qt::ShiftModifier)};
        update();return;
    }else if(!velocities && !remove && (tool==Draw || (tool==Glide && canGlide()))){
        const int tick=noteTickAt(pos.x(),e->modifiers().testFlag(Qt::AltModifier));
        const int remembered=tool==Glide?0:lengths[w.track][w.slot];
        // A drum hit starts at one grid cell. Keep a deliberate trim or
        // picked length, but an untouched default follows a grid change.
        const int unit=snapTicks(tick);
        const int fallback=drumMap(w.song,w.track)?(unit==1?Step:unit):PPQ;
        n={w.song.nextId,tick,std::min(remembered?remembered:fallback,(page.end()+Step-1)/Step*Step-tick),scale().nearest(pitch),velocity};
        n.colorGroup=colorGroup;n.slideNote=tool==Glide;
        if(n.slideNote && scale().command(n.pitch)){w.status->setText("A slide cannot point to an articulation key.");return;}
        action=Action::Draw;
    }else{selectNotes({});return;}
    if(action==Action::Copy || action==Action::Draw){
        const auto count=action==Action::Copy && chosen(notes[i].id) && selectionIds.contains(selected)?
                         int(selectionIds.size()):1;
        if(int(notes.size())+count>MaxNotes || w.song.nextId>1000000000-count){
            w.status->setText("Not enough room for every selected note.");
            return;
        }
    }
    drag=Drag{action,clip,clip,w.track,w.slot,w.song.nextId,n,pos};
    drag->pageOnPress=page.first;
    auto& d=*drag;
    if(action==Action::Draw||action==Action::Copy)d.draft.notes.push_back(n);
    if(action==Action::Copy)d.copyOrigin=selected;
    if((action==Action::Move || action==Action::Copy) && chosen(notes[i].id)){
        for(size_t j=0;j<notes.size();++j){
            if(j==size_t(i) || !chosen(notes[j].id))continue;
            auto target=j;
            if(action==Action::Copy){
                auto clone=notes[j];clone.id=d.nextId+1+int(d.linked.size());
                target=d.draft.notes.size();
                d.draft.notes.push_back(std::move(clone));
            }
            d.linked.push_back({j,target});
        }
    }else if(action!=Action::Copy)selectionIds.clear();
    selected=n.id;
    if(!n.slideNote && action!=Action::Erase && action!=Action::Velocity)w.preview(n.pitch,n.velocity);
    mouseMoveEvent(e);
}
void Roll::mouseReleaseEvent(QMouseEvent* e){
    if(!rect().contains(e->position().toPoint())){cancel();return;}
    seeking=false;
    if(marquee){
        marquee->last=e->position().toPoint();
        std::unordered_set<int> ids;
        for(const auto& n:w.clip().notes)if(highlighted(n))ids.insert(n.id);
        marquee.reset();
        selectNotes(std::move(ids));return;
    }
    if(keys.pointer){keySource(keys.pointer,0,PointerKey,0);return;}
    if(keyScroll){
        mouseMoveEvent(e);
        int y=keyScroll->pressY;keyScroll.reset();
        if(std::abs(e->position().y()-y)<9)w.preview(pitchAt({0,y}),velocity);
        return;
    }
    if(sourcePreview>0){
        auto end=sourcePreview;sourcePreview=-1;
        w.edit([&]{
            auto& p=w.song.tracks[w.track].placements[w.slot];
            if(p.source==p.length && end>p.source)extendThrough(end,false);
            else p.source=end;
        });
        updatePointer(e->position().toPoint(),e->modifiers());
        return;
    }
    if(!drag)return;
    mouseMoveEvent(e);
    auto d=std::move(*drag);drag.reset();
    if(d.track!=w.track || d.slot!=w.slot || d.nextId!=w.song.nextId || d.original!=w.clip()){
        w.sync();updatePointer(e->position().toPoint(),e->modifiers());return;
    }
    const bool copy=d.action==Action::Copy;
    int newVelocity=0,newLength=0,required=0;
    for(const auto& n:d.draft.notes)if(n.id==selected){
        if(copy && n.tick==d.anchor.tick && n.pitch==d.anchor.pitch){
            selected=d.copyOrigin;
            if((d.press-e->position().toPoint()).manhattanLength()<QApplication::startDragDistance()){
                // Ctrl/Shift-click toggles membership without cloning. A real
                // modifier-drag retains the existing motif-copy gesture.
                auto ids=selectionIds;
                if(selected>=0)ids.insert(selected);
                const int i=hit(d.press);
                if(i>=0){
                    const int id=w.clip().notes[i].id;
                    if(!ids.erase(id))ids.insert(id);
                    selectNotes(std::move(ids));
                }
            }
            w.sync();updatePointer(e->position().toPoint(),e->modifiers());return;
        }
        if(copy || d.action==Action::Draw || d.anchor.tick!=n.tick || n.length>d.anchor.length)
            required=n.tick+n.length;
        if(!n.slideNote){
            newVelocity=n.velocity;
            if(d.action!=Action::Velocity && d.action!=Action::Slide)newLength=n.length;
        }
        break;
    }
    // A group transpose must never turn a musical note into a silent
    // articulation command (or turn a command into an audible attack).
    if(!d.linked.empty()){
        const auto key=scale();
        const auto enteredCommand=[&](int origin,int next){
            return key.command(origin)!=key.command(next);
        };
        bool forbidden=false;
        for(const auto& n:d.draft.notes)if(n.id==selected)
            forbidden=enteredCommand(d.anchor.pitch,n.pitch);
        for(auto member:d.linked)
            forbidden|=enteredCommand(d.original.notes[member.from].pitch,d.draft.notes[member.to].pitch);
        if(forbidden){
            if(copy)selected=d.copyOrigin;
            w.sync();w.status->setText("This move crosses the instrument's command keys.");
            updatePointer(e->position().toPoint(),e->modifiers());return;
        }
    }
    if(copy)for(size_t i=d.original.notes.size();i<d.draft.notes.size();++i){
        const auto& n=d.draft.notes[i];
        if(std::any_of(d.original.notes.begin(),d.original.notes.end(),[&](const auto& other){
            return other.colorGroup==n.colorGroup && other.slideNote==n.slideNote &&
                   other.pitch==n.pitch && other.tick<n.tick+n.length && n.tick<other.tick+other.length;
        })){
            selected=d.copyOrigin;w.sync();
            w.status->setText("This group already has a note of that pitch here.");
            updatePointer(e->position().toPoint(),e->modifiers());return;
        }
    }
    if(required)for(auto member:d.linked){
        const auto& n=d.draft.notes[member.to];
        required=std::max(required,n.tick+n.length);
    }
    const bool unchanged=d.draft==d.original;
    Song before=w.song;
    if(required && !extendThrough(required)){
        if(copy)selected=d.copyOrigin;
        w.sync();updatePointer(e->position().toPoint(),e->modifiers());return;
    }
    if(copy)w.song.nextId+=1+int(d.linked.size());
    else if(d.action==Action::Draw)++w.song.nextId;
    w.clip()=std::move(d.draft);
    if(w.commit(before)||unchanged){
        if(copy){
            std::unordered_set<int> ids;
            for(int id=d.nextId;id<w.song.nextId;++id)ids.insert(id);
            selectNotes(std::move(ids));
        }
        if(newVelocity)velocity=newVelocity;
        const bool defaultHit=d.action==Action::Draw && drumMap(w.song,d.track) &&
                              newLength==d.anchor.length;
        if(newLength && !defaultHit)lengths[d.track][d.slot]=newLength;
    }
    updatePointer(e->position().toPoint(),e->modifiers());
}
}
