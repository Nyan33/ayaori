// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QApplication>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QToolTip>
#include <QSignalBlocker>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ui {
TimelinePane::Axis Arrangement::panAxis() const {
    // Pulling down brings earlier channels into view.
    return {scroll->value(),-1.,span()};
}
void Arrangement::setPanY(int y){scroll->setValue(y);}
TimelinePane::Axis Roll::panAxis() const {
    // The highest pitches are at the top. Pull down to see the octave above.
    const auto g=gridRect();
    return {bases[w.track],double(rows)/std::max(1,g.height()),g.width()};
}
void Roll::setPanY(int y){
    bases[w.track]=std::clamp(y,LowestKey,HighestKey+1-rows);
}
void TimelinePane::cancelHand(){
    if(!hand)return;
    const auto saved=*hand;
    hand.reset();
    if(saved.moved){
        page.extent=saved.extent;
        setPanY(saved.axis.value);
        pan(saved.first);
    }
    unsetCursor();
}
bool TimelinePane::panEvent(QEvent* e,bool busy){
    const auto kind=e->type();
    if(kind==QEvent::MouseButtonPress || kind==QEvent::MouseButtonDblClick){
        auto* m=static_cast<QMouseEvent*>(e);
        if(!hand && m->button()!=Qt::MiddleButton)return false;
        if(!hand && !busy && m->buttons()==Qt::MiddleButton){
            setFocus(Qt::MouseFocusReason);
            QToolTip::hideText();
            const auto axis=panAxis();
            hand=Hand{m->position().toPoint(),page.first,page.extent,
                      double(page.length)/std::max(1,axis.width),axis};
            setCursor(Qt::ArrowCursor);
        }
        m->accept();return true;
    }
    if(!hand){
        // A release can arrive after Escape, after loss of capture, or
        // while a different button owns a note/clip drag.
        if(kind==QEvent::MouseButtonRelease &&
           static_cast<QMouseEvent*>(e)->button()==Qt::MiddleButton){
            e->accept();return true;
        }
        return false;
    }
    if(kind==QEvent::ShortcutOverride || kind==QEvent::KeyPress){
        if(static_cast<QKeyEvent*>(e)->key()!=Qt::Key_Escape)return false;
        if(kind==QEvent::KeyPress)cancelHand();
        e->accept();return true;
    }
    if(kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate || kind==QEvent::Hide ||
       kind==QEvent::UngrabMouse || kind==QEvent::TouchCancel){
        cancelHand();return false;
    }
    if(kind==QEvent::Wheel || kind==QEvent::ToolTip || kind==QEvent::TouchBegin ||
       kind==QEvent::TouchUpdate || kind==QEvent::TouchEnd){
        e->accept();return true;
    }
    if(kind!=QEvent::MouseMove && kind!=QEvent::MouseButtonRelease)return false;
    auto* m=static_cast<QMouseEvent*>(e);
    m->accept();
    const bool release=kind==QEvent::MouseButtonRelease;
    if(release && m->button()!=Qt::MiddleButton)return true;
    if(!release && !m->buttons().testFlag(Qt::MiddleButton)){
        cancelHand();return true;
    }
    const auto pos=m->position().toPoint(),delta=pos-hand->origin;
    if(!hand->moved && delta.manhattanLength()>=QApplication::startDragDistance()){
        hand->moved=true;
        setCursor(Qt::ClosedHandCursor);
    }
    if(hand->moved){
        // Resolve against the mouse-down snapshot, never the last event.
        // Clamping at either edge must not cause drift on the way back.
        const double first=hand->first-delta.x()*hand->ticksPerPixel;
        setPanY(hand->axis.value+int(std::lround(delta.y()*hand->axis.unitsPerPixel)));
        pan(int(std::lround(std::clamp(first,0.,double(page.limit-page.length)))));
    }
    if(release){
        hand.reset();
        unsetCursor();
        if(rect().contains(pos))updatePointer(pos,m->modifiers());
    }
    return true;
}
void Arrangement::bindTimeline(){
    horizontal=new QScrollBar(Qt::Horizontal,this);
    horizontal->setObjectName("timelineScroll");
    horizontal->setAccessibleName("Scroll the arrangement in time");
    horizontal->setToolTip("Pan: middle-drag  ·  Scroll in time: Shift+wheel  ·  Zoom: Ctrl+wheel  ·  Go to bar: Ctrl+G");
    horizontal->setFocusPolicy(Qt::NoFocus);
    connect(horizontal,&QScrollBar::valueChanged,this,[this](int value){
        page.position(value*Step);
        if(!horizontal->isSliderDown())syncTimeline();
        update();
    });
    connect(horizontal,&QScrollBar::sliderReleased,this,[this]{syncTimeline();});
    // Pan continuously only after a real drag has started. A stationary
    // click on the last bar or an idle cursor must never move the view.
    connect(&w.pulse,&QTimer::timeout,this,[this]{
        const bool dragging=(range && range->moved) ||
            (curve && curve->kind!=CurveDrag::Point && curve->moved) ||
            (block && block->moved);
        if(!isVisible() || !dragging)return;
        const int border=w.prefs.touch?20:12;
        const int direction=pointer.x()<left()+border?-1:pointer.x()>=left()+span()-border?1:0;
        if(!direction)return;
        const int before=page.first;
        const int speed=std::clamp(std::abs(direction<0?pointer.x()-left():pointer.x()-left()-span())/24,1,6);
        pan(page.first+direction*speed*std::max(Step,page.length/(128*Step)*Step));
        if(page.first!=before)updateDraft(pointer,QApplication::keyboardModifiers());
    });
}
int Arrangement::bottom() const {return height()-(w.prefs.touch?20:12);}
void Arrangement::syncTimeline(){
    page.extend(std::max(w.song.endTick(),w.song.cycle.end),horizontal->isSliderDown());
    QSignalBlocker lock(horizontal);
    horizontal->setGeometry(left(),bottom(),span(),height()-bottom());
    horizontal->setRange(0,(page.extent-page.length)/Step);
    horizontal->setSingleStep(std::max(1,page.length/(Step*32)));
    horizontal->setPageStep(page.length/Step);
    horizontal->setValue(page.first/Step);
    horizontal->setEnabled(horizontal->maximum()>0);
}
void Arrangement::pan(int first){
    page.position(first);
    syncTimeline();
    update();
}
void Arrangement::ensureTime(int tick){
    if(tick>=page.first && tick<page.end())return;
    if(tick==page.end() && tick==w.song.endTick())return;
    pan(tick/page.length*page.length);
}
void Arrangement::follow(int t){
    // If the user is browsing elsewhere, leave that view alone. Only follow
    // a playhead crossing the viewport we were actually watching.
    if(w.sound.playing() && !hand && !range && !curve && !block && !horizontal->isSliderDown() &&
       lastPlaying>=page.first && lastPlaying<page.end() && (t<page.first || t>=page.end()))
        ensureTime(t);
    lastPlaying=t;
}
void Arrangement::fitSong(){
    cancel();page.fit(std::max(w.song.endTick(),w.song.cycle.end));
    pan(0);
}
void Arrangement::goToBar(){
    bool ok=false;
    const auto& meter=w.song.meter;
    const int last=meter.position(MaxSongTicks-1).bar;
    const auto bar=QInputDialog::getInt(&w,"Go to bar","Bar number",
        std::min(last,meter.position(w.tick()).bar),1,last,1,&ok);
    if(!ok)return;
    const int at=meter.tick({bar,1,0});
    if(at<0)return;
    if(w.mode!=View::Arrange)w.changeView(View::Arrange);
    // Always return to an editable grid after a full-song overview.
    if(page.length>SongTicks)page.reset();
    pan(at);
    w.seek(at);
}
void Arrangement::wheelEvent(QWheelEvent* e){
    const auto pixels=e->pixelDelta(),angle=e->angleDelta();
    int delta=pixels.y()?pixels.y():angle.y();
    if(e->modifiers().testFlag(Qt::ControlModifier)){
        if(delta){
            const int anchor=e->position().x()<left()?span()/2:int(e->position().x())-left();
            page.zoom(anchor,span(),delta>0);syncTimeline();update();
        }
    }else if(e->modifiers().testFlag(Qt::ShiftModifier) || pixels.x() || angle.x()){
        const int px=pixels.x()?pixels.x():pixels.y();
        const int steps=angle.x()?angle.x():angle.y();
        const double change=px?double(px)*page.length/span():double(steps)*page.length/(120.*8.);
        scrollResidual-=change;
        const int n=int(scrollResidual/Step);
        if(n){scrollResidual-=n*Step;pan(page.first+n*Step);}
    }else{
        const int step=pixels.y()?pixels.y():angle.y()*lineHeight()/120;
        scroll->setValue(scroll->value()-step);
    }
    e->accept();
}
int Arrangement::slotAt(int track,int x) const {
    // At most two sources per track. An empty source (the dashed outline)
    // is never a hit target above a real placement.
    if(x<left() || x>=left()+span())return -1;
    int empty=-1;
    for(int s:{0,1}){
        const auto bounds=cell(track,s);
        if(bounds.isEmpty() || x<bounds.left() || x>bounds.right())continue;
        if(!w.song.tracks[track].clips[s].notes.empty())return s;
        if(empty<0 || s==w.slot)empty=s;
    }
    return empty;
}
bool Arrangement::placeAt(int track,int slot,Placement placement){
    if(!placement.valid(slot) || track<0 || track>=int(w.song.tracks.size()))return false;
    auto& tr=w.song.tracks[track];
    if(!tr.active)return false;
    auto& p=tr.placements[slot];
    if(p==placement)return true;
    const auto old=w.song;
    p=placement;
    if(!tr.validPlacements()){
        p=old.tracks[track].placements[slot];
        w.status->setText("This placement overlaps another pattern. Move it to an empty range.");
        return false;
    }
    if(!w.commit(old))return false;
    w.select(track,slot);
    w.roll->referenceTick=tr.start(slot);
    if(tr.start(slot)>=page.end() || tr.end(slot)<=page.first)ensureTime(tr.start(slot));
    return true;
}
bool Arrangement::canRepeatVisible(int track,int slot) const{
    const auto& tr=w.song.tracks[track];
    const auto& p=tr.placements[slot];
    // A masked B has a nonzero phase. Do not promise to loop a prefix
    // different from what is visible, or rephase legacy arrangements.
    return p.length<p.source && tr.visibleStart(slot)==tr.start(slot);
}
QString Arrangement::periodName(int track,int slot,int ticks) const{
    const auto& meter=w.song.meter;
    const int first=w.song.tracks[track].start(slot);
    const auto pos=meter.position(first);
    const int size=meter.at(first).barTicks();
    if(pos.beat==1 && !pos.part && ticks%size==0 &&
       std::none_of(meter.points.begin(),meter.points.end(),[&](const auto& point){
           return point.tick>first && point.tick<first+ticks;
       })){
        return ticks==size?"1 bar":QString("%1 bars").arg(ticks/size);
    }
    return QString("%1/16").arg(ticks/Step);
}
void Arrangement::adjustSpan(int track,int slot,SpanEdit edit){
    const bool repeat=edit!=SpanEdit::Move;
    const bool visible=edit==SpanEdit::RepeatVisible;
    if(visible && !canRepeatVisible(track,slot))return;
    const auto& meter=w.song.meter;
    const auto& tr=w.song.tracks[track];
    auto p=tr.placements[slot];
    const int first=p.start(slot),end=first+p.length;
    const int current=meter.position(repeat?end-1:first).bar;
    const int last=meter.position(repeat?MaxSongTicks-1:MaxSongTicks-p.length).bar;
    bool ok=false;
    const QString name=w.trackTitle(track)+(slot?" B":" A");
    const QString label=repeat?
        (visible?"Repeat visible part: ":"Source period: ")+periodName(track,slot,visible?p.length:p.source)+
            "\nThrough bar (inclusive)":QString("Start at bar");
    const auto bar=QInputDialog::getInt(&w,(repeat?"Repeat ":"Move ")+name,
        label,current,repeat?current:1,last,1,&ok);
    if(!ok || p!=tr.placements[slot])return;
    if(repeat){
        const int to=bar==last?MaxSongTicks:meter.tick({bar+1,1,0});
        if(to<=end)return;
        if(visible)p.source=p.length;
        p.length=to-first;
    }else{
        const int at=meter.tick({bar,1,0});
        if(at<0 || at==first)return;
        p.first=at;
    }
    if(placeAt(track,slot,p) && repeat)ensureTime(first+p.length-1);
}

void Window::seek(int at){
    if(roll->armed())roll->releaseKeys();
    at=std::clamp(at,0,MaxSongTicks);
    // Inspect an empty future bar without padding the save or WAV. The
    // player still stops at the last event unless a loop was set there.
    if(at>clock.endTick)clock=timeline(song,Rate,at);
    sound.seek(clock.frame(at));
    if(mode==View::Arrange)arrange->ensureTime(at);
    refresh();
}
}
