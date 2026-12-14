// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QApplication>
#include <QInputDialog>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ui {
void Roll::bindTimeline(){
    horizontal=new QScrollBar(Qt::Horizontal);
    horizontal->setObjectName("pianoScroll");
    horizontal->setAccessibleName("Scroll the piano roll in time");
    horizontal->setToolTip("Pan: middle-drag  ·  Scroll: Shift+wheel or PgUp/PgDn  ·  Zoom: Ctrl+wheel  ·  Go to bar: Ctrl+G  ·  Fit: Ctrl+0");
    horizontal->setFocusPolicy(Qt::NoFocus);
    connect(horizontal,&QScrollBar::valueChanged,this,[this](int value){
        pan(value*Step);
    });
    connect(horizontal,&QScrollBar::sliderReleased,this,[this]{syncTimeline();});
    // An actual pencil/resize/move gesture can cross the viewport
    // boundary. Neither a stationary click nor a hover starts a pan.
    connect(&w.pulse,&QTimer::timeout,this,[this]{
        if(!isVisible() || !drag || drag->action==Action::Erase ||
           drag->action==Action::Velocity || drag->action==Action::Slide)return;
        auto& d=*drag;
        if(std::abs(d.last.x()-d.press.x())<QApplication::startDragDistance())return;
        const auto g=gridRect();
        const int border=w.prefs.touch?20:12;
        const int direction=d.last.x()<g.left()+border?-1:d.last.x()>=g.right()-border?1:0;
        if(!direction || !rect().contains(d.last))return;
        const auto here=d.last;
        const int old=page.first;
        pan(old+direction*std::max(Step,page.length/(Step*128)*Step));
        if(page.first==old)return;
        QMouseEvent movement(QEvent::MouseMove,here,mapToGlobal(here),Qt::NoButton,
                             Qt::LeftButton,QApplication::keyboardModifiers());
        mouseMoveEvent(&movement);
    });
}
int Roll::spanTicks() const {return page.length;}
int Roll::xAt(int tick) const {
    // Scale in double before multiplying; local ticks can be millions.
    const auto g=gridRect();
    return g.left()+int(std::floor(double(tick-page.first)*g.width()/page.length));
}
int Roll::contentEnd() const {
    int result=w.song.tracks[w.track].placements[w.slot].source;
    for(const auto& n:w.clip().notes)result=std::max(result,n.tick+n.length);
    return result;
}
void Roll::syncTimeline(){
    if(!horizontal)return;
    const auto& p=w.song.tracks[w.track].placements[w.slot];
    const int limit=MaxSongTicks-passage().origin;
    if(pageClip!=w.clip().id){
        pageClip=w.clip().id;
        fullLength=false;
        customZoom=false;
        page.first=page.extent=0;
        residual=0;
        lastPlaying=-1;
    }
    const int normal=!fullLength && p.source<p.length?std::min(p.source,ClipTicks):ClipTicks;
    if(!customZoom)page.length=normal;
    page.length=std::min(page.length,limit);
    page.position(std::min(page.first,limit-page.length));
    page.extend(contentEnd(),horizontal->isSliderDown());
    page.extent=std::clamp(page.extent,page.end(),limit);
    QSignalBlocker lock(horizontal);
    horizontal->setFixedHeight(w.prefs.touch?20:12);
    horizontal->setRange(0,(page.extent-page.length)/Step);
    horizontal->setSingleStep(std::max(1,page.length/(Step*32)));
    horizontal->setPageStep(page.length/Step);
    horizontal->setValue(page.first/Step);
    horizontal->setEnabled(horizontal->maximum()>0);
}
void Roll::pan(int first){
    page.position(first);
    syncTimeline();
    refreshGuides();
    update();
}
void Roll::revealTime(int tick){
    if(tick<0 || (tick>=page.first && tick<page.end()))return;
    pan(tick/page.length*page.length);
}
void Roll::revealNotes(int local){
    // On an explicit jump avoid opening a seemingly empty roll if the
    // requested phrase is in a different octave. Ordinary scrolling and
    // playback never take control of the user's chosen keyboard range.
    auto& base=bases[w.track];
    const Note* nearest=nullptr;
    int distance=MaxSongTicks+1;
    for(const auto& n:w.clip().notes){
        if(n.tick>=page.end() || n.tick+n.length<=page.first)continue;
        if(n.pitch>=base && n.pitch<base+rows)return;
        const int gap=std::max({n.tick-local,local-n.tick-n.length+1,0});
        if(gap<distance){nearest=&n;distance=gap;}
    }
    if(!nearest)return;
    base=std::clamp(nearest->pitch-rows/2,LowestKey,HighestKey+1-rows);
    update();
}
void Roll::followTime(){
    const int at=localTime();
    if(w.followPlayhead->isChecked() && w.sound.playing() && !gesture() &&
       !horizontal->isSliderDown()){
        const int next=page.followStart(at,lastPlaying);
        if(next!=page.first)pan(next);
    }
    lastPlaying=at;
}
void Roll::fitSource(){
    cancel();customZoom=true;
    page.fit(contentEnd());
    pan(0);
}
void Roll::goToBar(){
    // Same bar numbers as the playlist, not a second local bar system.
    const auto& meter=w.song.meter;
    const int origin=passage().origin;
    const auto& row=w.song.tracks[w.track];
    const int first=row.visibleStart(w.slot);
    bool ok=false;
    const int bar=QInputDialog::getInt(&w,"Piano roll · Go to bar","Song bar",
        meter.position(origin+page.first).bar,meter.position(first).bar,
        meter.position(MaxSongTicks-1).bar,1,&ok);
    if(!ok)return;
    const int at=meter.tick({bar,1,0});
    if(at<0)return;
    cancel();
    if(page.length>ClipTicks)customZoom=false;
    // A linked source can be viewed through another pass. Jumping only
    // changes this editor's address, never the loop or audio position.
    if(first<row.end(w.slot) && at<row.end(w.slot))
        referenceTick=std::max(at,first);
    syncTimeline();
    const int local=std::max(0,at-passage().origin);
    pan(local);
    revealNotes(local);
    w.syncRollTools();
    setFocus();
}
void Roll::wheelEvent(QWheelEvent* e){
    if(gesture()){e->accept();return;}
    const auto pixels=e->pixelDelta(),angle=e->angleDelta();
    const auto pos=e->position().toPoint();
    int delta=pixels.y()?pixels.y():angle.y();
    const auto g=gridRect();
    if(e->modifiers()&Qt::ControlModifier){
        if(delta){
            const int anchor=pos.x()<g.left()?g.width()/2:pos.x()-g.left();
            if(delta<0 || page.length>16*Step){
                customZoom=true;
                page.zoom(anchor,g.width(),delta>0);
                pan(page.first);
            }
        }
    }else if(e->modifiers()&Qt::ShiftModifier || pixels.x() || angle.x()){
        const int px=pixels.x()?pixels.x():pixels.y();
        const int steps=angle.x()?angle.x():angle.y();
        const double change=px?double(px)*page.length/g.width():double(steps)*page.length/(120.*8.);
        residual=std::clamp(residual-change,-double(MaxSongTicks),double(MaxSongTicks));
        const int amount=int(residual/Step)*Step;
        if(amount){residual-=amount;pan(page.first+amount);}
    }else if(delta){
        auto& pitch=bases[w.track];
        pitch=std::clamp(pitch+(delta>0?3:-3),LowestKey,HighestKey+1-rows);
        update();
    }
    updatePointer(pos,e->modifiers());
    e->accept();
}

bool Roll::extendThrough(int end,bool wholeBar){
    // A one-shot may grow with the notes in a single undo record. A
    // deliberately shortened clip, a linked loop or a neighbouring phrase
    // is never silently replaced. Browsing alone changes no project data.
    auto& track=w.song.tracks[w.track];
    auto& place=track.placements[w.slot];
    if(end<=std::min(place.source,place.length))return true;
    if(place.source!=place.length){
        w.status->setText(place.source<place.length?
            "Linked phrase: move the repeat end on the ruler before writing beyond it.":
            "Trimmed phrase: extend its right edge in the arrangement first.");
        return false;
    }
    const int start=track.start(w.slot);
    const int other=1-w.slot;
    int limit=MaxSongTicks;
    if(!track.clips[other].notes.empty() && track.start(other)>start)
        limit=track.start(other);
    if(start+end>limit){
        w.status->setText(limit<MaxSongTicks?"The next phrase is in the way. Move it first.":"End of the timeline.");
        return false;
    }
    if(wholeBar){
        auto next=w.song.meter.position(start+end-1).bar+1;
        const int boundary=w.song.meter.tick({next,1,0});
        end=std::min(limit,boundary<0?MaxSongTicks:boundary)-start;
    }
    place.source=place.length=end;
    return true;
}
}
