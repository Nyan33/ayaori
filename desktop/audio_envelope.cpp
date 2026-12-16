// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "project_browser.hpp"
#include "audio_clip_view.hpp"
#include "audio_editor.hpp"
#include "audio_fades.hpp"
#include <QInputDialog>
#include <QPainterPath>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ui {
namespace {
using Hit=Arrangement::AudioHit;
QString title(const Window& w,int track,const AudioRegion& clip){
    return clip.label.empty()?w.trackTitle(track):QString::fromStdString(clip.label);
}
const QColor dark("#111721"),light("#fffdf8");
// Project gestures and painting use exactly the same sample clock. Interpolate
// between adjacent ticks for sub-grid fades at high zoom or during tempo ramps.
struct Grid {
    const Arrangement& a;
    const ClockMap& time;
    int track;
    int rail() const{return a.w.prefs.touch?23:18;}
    int size() const{return a.w.prefs.touch?13:9;}
    int pixel(int frame) const {
        const int t=time.tick(frame);
        const double part=double(frame-time.frame(t))/std::max(1,time.frame(t+1)-time.frame(t));
        return a.left()+int(std::lround((t+part-a.page.first)*a.span()/a.page.length));
    }
    int frame(int x) const {
        const double when=std::clamp(a.page.first+double(x-a.left())*a.page.length/a.span(),0.,double(time.endTick));
        const int t=int(when);
        return time.frame(t)+int(std::lround((when-t)*(time.frame(t+1)-time.frame(t))));
    }
    QRect box(const AudioSpan& range) const {
        const auto row=a.band(a.rowFor(track));
        if(row.isEmpty() || !range.valid())return {};
        const int left=a.xAt(range.firstTick),end=pixel(range.end);
        return {left,row.y()+1,std::max(5,end-left-1),row.height()-3};
    }
    bool missing(int index) const{
        return a.w.song.tracks[track].audioAt(index).data->source.missing;
    }
    // A missing recording has a one-bar *display* only. Leave its source,
    // start, end, fade pairs, cut and loop count unchanged for relinking.
    QRect display(const AudioSpan& range,int index) const{
        auto r=box(range);
        if(missing(index) && !r.isEmpty()){
            const auto bar=a.w.song.meter.at(range.firstTick).barTicks();
            r.setWidth(std::max(1,a.xAt(std::min(MaxSongTicks,range.firstTick+bar))-r.x()));
        }
        return r;
    }
    int y(QRect r,float gain) const {
        return r.bottom()-3-int(std::lround(gain*(r.height()-rail()-7)));
    }
    QPoint natural(const LaneFades& map,int index,int side,bool bend) const {
        if(missing(index))return {-1,-1};
        const auto& c=map.clips[index];
        const auto& span=c.span;
        const auto r=box(span);
        const int start=side?span.end:span.first;
        const int direction=side?-1:1;
        const int end=start+direction*c.edge[side].frames;
        const int width=std::abs(pixel(start)-pixel(end));
        if(r.width()<size()+5 || (bend && width<12))return {-1,-1};
        if(!bend){
            const int dx=size()/2+1;
            return {std::clamp(pixel(end)+direction*dx,r.left()+dx,r.right()-dx),r.top()+rail()/2};
        }
        // Separate the two circles at a crossing; both remain hittable.
        const int distance=std::lround(c.edge[side].frames*(c.edge[side].partner>=0?.36:.5));
        const int at=std::clamp(start+direction*distance,span.first,span.end-1);
        return {pixel(at),y(r,map.gain(index,at))};
    }
};
// In a punch-in a child's automatic edge can land exactly on a manual
// parent handle. Keep the topmost handle where its curve ends; offset the
// underlying triangle just enough to grab it. Dragging uses the true frame
// anchor, so a displaced handle does not change the duration on mouse-down.
struct Header {
    const Grid& g;
    const LaneFades& map;
    std::vector<std::array<QPoint,2>> corners;
    std::vector<int> reserved;
    Header(const Grid& grid,const LaneFades& fades):g(grid),map(fades){
        if(!g.a.showFades)return;
        corners.resize(map.count);
        reserved.reserve(2*map.count);
        const int distance=g.size()+4;
        for(auto it=map.order.rbegin();it!=map.order.rend();++it){
            const auto idx=*it;
            if(g.missing(idx)){
                corners[idx]={QPoint(-1,-1),QPoint(-1,-1)};
                continue;
            }
            const auto r=g.box(map.clips[idx].span);
            for(int side:{0,1}){
                const auto pt=g.natural(map,idx,side,false);
                auto& dest=corners[idx][side];
                dest=pt;
                if(pt.x()<g.a.left()-distance || pt.x()>g.a.left()+g.a.span()+distance)continue;
                for(int step:{0,-1,1,-2,2}){
                    const int x=pt.x()+step*distance;
                    if(x<r.left()+g.size()/2 || x>r.right()-g.size()/2)continue;
                    const auto next=std::lower_bound(reserved.begin(),reserved.end(),x-distance+1);
                    if(next!=reserved.end() && *next<x+distance)continue;
                    dest.setX(x);
                    reserved.insert(next,x);
                    break;
                }
            }
        }
    }
    QPoint handle(int index,int side,bool bend) const {
        return bend?g.natural(map,index,side,true):corners[index][side];
    }
    QRect label(QRect row,int needed) const {
        row.adjust(6,0,-6,0);
        const int padding=g.size()/2+5;
        int left=row.left();
        QRect best;
        auto tryGap=[&](int right){
            if(right-left+1>best.width())best=QRect(left,row.y(),right-left+1,row.height());
        };
        // Use the first unbroken gap where the full name fits, otherwise
        // elide in the longest free gap instead of painting through a handle.
        auto it=std::lower_bound(reserved.begin(),reserved.end(),left-padding);
        for(;it!=reserved.end() && *it<=row.right()+padding;++it){
            tryGap(*it-padding-1);
            if(best.width()>=needed)return best;
            left=*it+padding+1;
        }
        tryGap(row.right());
        return best;
    }
};
void paintHandle(QPainter& p,QPoint pt,int side,bool bend,int size,bool active,bool automatic){
    if(pt==QPoint(-1,-1))return;
    const auto fill=active?amber:automatic?light:QColor("#ffe3a2");
    p.setBrush(fill);p.setPen(QPen(dark,1.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    if(bend){p.drawEllipse(pt,size/2+1,size/2+1);return;}
    const int d=side?-size:size;
    const auto top=pt-QPoint(d/2,size/2);
    p.drawPolygon(QPolygon{top,top+QPoint(d,0),top+QPoint(0,size)});
}
}
QRect Arrangement::audioRect(int track,int index) const{
    const auto& lane=w.song.tracks[track];
    if(index<0 || index>=lane.audioCount())return {};
    return Grid{*this,w.clock,track}.display(audioSpan(lane.audioAt(index),w.clock),index);
}
QPoint Arrangement::fadeHandle(int track,int index,int side,bool bend) const{
    const auto& lane=w.song.tracks[track];
    if(!showFades || side<0 || side>1 || index<0 || index>=lane.audioCount())return {-1,-1};
    const Grid grid{*this,w.clock,track};
    const LaneFades map(lane,w.clock,w.song.autoCrossfade);
    return Header(grid,map).handle(index,side,bend);
}
Arrangement::AudioHit Arrangement::audioHit(int track,QPoint pos) const {
    const auto& lane=w.song.tracks[track];
    if(!lane.audioCount() || pos.x()<left() || pos.x()>=left()+span())return {};
    const LaneFades map(lane,w.clock,w.song.autoCrossfade);
    const Grid grid{*this,w.clock,track};
    const Header layout(grid,map);
    int best=std::numeric_limits<int>::max();
    Hit pick;
    const int radius=w.prefs.touch?12:7;
    for(int idx:map.order){
        const auto r=grid.display(map.clips[idx].span,idx);
        if(!r.adjusted(-2,0,2,0).contains(pos))continue;
        if(best==std::numeric_limits<int>::max() && r.contains(pos))pick={Hit::Body,idx};
        if(!showFades || grid.missing(idx))continue;
        for(int side:{0,1})for(bool bend:{false,true}){
            const auto pt=layout.handle(idx,side,bend);
            if(pt==QPoint(-1,-1))continue;
            const auto diff=pt-pos;
            if(std::abs(diff.x())>radius || std::abs(diff.y())>radius)continue;
            const int distance=diff.x()*diff.x()+diff.y()*diff.y();
            if(distance<=best){
                best=distance;pick={bend?Hit::Bend:Hit::Length,idx,side,pt};
            }
        }
    }
    return pick;
}
void Arrangement::drawAudio(QPainter& p,int t){
    const bool moving=audioDrag && audioDrag->track==t && audioDrag->moved;
    const bool invalid=moving && !audioDrag->allowed;
    std::optional<Track> draft;
    std::optional<ClockMap> draftClock;
    if(moving && !invalid && audioDrag->hit.index<w.song.tracks[t].audioCount()){
        draft=w.song.tracks[t];
        draft->audioAt(audioDrag->hit.index).region=audioDrag->draft;
        if(audioDrag->mate>=0 && audioDrag->mate<draft->audioCount())
            draft->audioAt(audioDrag->mate).region->fades[1-audioDrag->hit.side]=audioDrag->paired;
        draftClock=timelineRange(w.song,Rate,MaxSongTicks);
    }
    const auto& lane=draft?*draft:w.song.tracks[t];
    const auto& time=draftClock?*draftClock:w.clock;
    const Grid g{*this,time,t};
    const LaneFades map(lane,time,w.song.autoCrossfade);
    const int header=g.rail();
    const Header layout(g,map);
    const QFontMetrics metrics(type(11,true));
    const bool selected=t==w.track && !selectedId;
    const bool muted=w.song.value({Param::Mute,t+1},w.tick());
    const auto base=invalid?red:muted?QColor("#94999e"):trackColor[t];
    const QRect limits(left(),head(),span(),bottom()-head());
    // Separate passes keep the outgoing waveform visible behind the incoming
    // clip, and the gain curves and handles on top of both.
    p.save();p.setClipRect(limits,Qt::IntersectClip);
    for(int n=0;n<map.count;++n){
        const auto idx=map.order[n];
        const auto r=g.display(map.clips[idx].span,idx);
        if(!r.intersects(limits))continue;
        if(g.missing(idx)){
            p.fillRect(r,QColor("#b4263a"));
            const auto area=r.intersected(limits).adjusted(5,0,-5,0);
            if(area.width()>15)text(p,area,metrics.elidedText("Missing",Qt::ElideRight,area.width()),light,11,true);
            continue;
        }
        const auto body=n%2?base.darker(110):base;
        p.fillRect(r,body);
        p.fillRect(r.x(),r.y(),r.width(),header,selected?dark:body.darker(113));
        auto row=r.intersected(limits);
        if(n+1<map.count)row.setRight(std::min(row.right(),g.box(map.clips[map.order[n+1]].span).left()-1));
        row.setHeight(header);
        const auto name=title(w,t,*lane.audioAt(idx).region);
        row=layout.label(row,metrics.horizontalAdvance(name));
        if(row.width()>10)
            text(p,row,metrics.elidedText(name,Qt::ElideRight,row.width()),selected?body:dark,11,true);
        p.fillRect(r.left(),r.top(),1,r.height(),body.darker(150));
        if(selected){p.setPen(body);p.setBrush(Qt::NoBrush);p.drawRect(r.adjusted(0,0,-1,-1));}
    }
    for(int idx:map.order){
        if(g.missing(idx))continue;
        const auto& slot=lane.audioAt(idx);
        const auto& range=map.clips[idx].span;
        const auto r=g.box(range);
        if(!r.intersects(limits))continue;
        auto at=[&](int x){return std::clamp(g.frame(x),range.first,range.end-1);};
        auto level=[&](int x){return map.gain(idx,at(x));};
        int edge=r.left();
        for(int pass=0;pass<slot.region->repeats;++pass){
            const int begin=range.boundary(time,pass),end=range.boundary(time,pass+1);
            const int next=pass+1==slot.region->repeats?r.right()+1:g.pixel(end);
            if(next>edge && next>limits.left() && edge<=limits.right()){
                const QRect wave(edge,r.top()+header+2,next-edge,r.height()-header-4);
                const auto source=[&](int x){
                    return range.ticks || time.boundaries.empty()?double(x-edge)/(next-edge):
                           double(g.frame(x)-begin)/std::max(1,end-begin);
                };
                drawWaveform(p,wave,slot,dark,false,source,level);
                if(pass && next-edge>=5){
                    p.setPen(QPen(base.darker(165),1,Qt::DashLine));
                    p.drawLine(edge,wave.top(),edge,wave.bottom());
                }
            }
            edge=next;
        }
    }
    if(!showFades){p.restore();return;}
    // Fill each attenuated run up to the body edge, never through the
    // title rail. One winding fill keeps overlaps from stacking opacity.
    QPainterPath shade,line;
    shade.setFillRule(Qt::WindingFill);
    for(int idx:map.order){
        if(g.missing(idx))continue;
        const auto& c=map.clips[idx];
        const auto r=g.box(c.span);
        const auto visible=r.intersected(limits);
        if(visible.isEmpty())continue;
        if(c.edge[0].frames || c.edge[1].frames || (w.song.autoCrossfade && map.count>1)){
            const int top=r.top()+header;
            bool drawing=false;
            QPoint prior;
            for(int x=visible.left();x<=visible.right();++x){
                const int f=x==r.left()?c.span.first:x==r.right()?c.span.end-1:std::clamp(g.frame(x),c.span.first,c.span.end-1);
                const auto amount=map.gain(idx,f);
                const QPoint point(x,g.y(r,amount));
                if(!drawing && amount<1.f){
                    const QPoint start=x>visible.left()?prior:point;
                    line.moveTo(start);
                    shade.moveTo(start.x(),top);
                    shade.lineTo(start);
                }
                if(drawing || amount<1.f){
                    line.lineTo(point);
                    shade.lineTo(point);
                    if(amount>=1.f || x==visible.right()){
                        // The last sample is at the left of the last pixel.
                        const int end=x+(amount<1.f?1:0);
                        shade.lineTo(end,point.y());
                        shade.lineTo(end,top);
                        shade.closeSubpath();
                    }
                }
                drawing=amount<1.f;prior=point;
            }
        }
    }
    // Match the pixel-aligned body at fractional DPI. Only smooth the
    // overlaid curve; smoothing the fill can tint the last title row.
    p.fillPath(shade,QColor(0,0,0,90));
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(dark,3.3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(line);
    p.setPen(QPen(light,1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPath(line);
    for(int idx:map.order){
        if(g.missing(idx) || !g.box(map.clips[idx].span).intersects(limits))continue;
        for(int side:{0,1})for(bool bend:{false,true}){
            const auto point=layout.handle(idx,side,bend);
            const auto& fade=lane.audioAt(idx).region->fades[side];
            const bool active=moving && audioDrag->hit.index==idx && audioDrag->hit.side==side;
            paintHandle(p,point,side,bend,g.size(),active,fade.duration<0);
        }
    }
    p.restore();
}
void Arrangement::beginAudio(int t,QPoint point){
    const auto hit=audioHit(t,point);
    if(hit.index<0)return;
    const auto& lane=w.song.tracks[t];
    if(lane.audioAt(hit.index).data->source.missing)return;
    const auto& clip=*lane.audioAt(hit.index).region;
    AudioDrag d{t,tickAt(point.x()),clip,clip,hit,point};
    if(hit.kind!=Hit::Body){
        const auto map=LaneFades(lane,w.clock,w.song.autoCrossfade);
        const auto& c=map.clips[hit.index];
        const auto& edge=c.edge[hit.side];
        if(hit.kind==Hit::Length){
            const int frame=hit.side?c.span.end-edge.frames:c.span.first+edge.frames;
            d.anchor=point.x()-Grid{*this,w.clock,t}.pixel(frame);
        }
        // Only pair two following edges; never change a pinned neighbour.
        const int link=edge.partner;
        if(hit.kind==Hit::Bend && link>=0 && map.clips[link].edge[1-hit.side].partner==hit.index){
            d.mate=link;
            d.paired=d.other=lane.audioAt(link).region->fades[1-hit.side];
        }
    }
    audioDrag=std::move(d);
}
void Arrangement::draftAudio(QPoint pos,Qt::KeyboardModifiers mods){
    auto& d=*audioDrag;
    const auto& lane=w.song.tracks[d.track];
    const auto [kind,index,side,center]=d.hit;
    if(index>=lane.audioCount() || d.mate>=lane.audioCount() || lane.audioAt(index).region!=d.original){
        cancel();return;
    }
    d.draft=d.original;d.paired=d.other;
    const bool alt=mods.testFlag(Qt::AltModifier);
    if(kind==Hit::Body){
        const auto tick=std::clamp(d.original.tick+tickAt(pos.x())-d.anchor,0,MaxSongTicks-Step);
        d.draft.tick=tick;
        auto candidate=lane;
        candidate.audioAt(index).region=d.draft;
        // A move may extend the project beyond the old preview clock, but
        // must not introduce out-of-range or >16-way simultaneous playback.
        try{
            const LaneFades preview(candidate,timelineRange(w.song,Rate,MaxSongTicks),w.song.autoCrossfade);
            d.allowed=true;
        }catch(const std::invalid_argument&){d.allowed=false;}
        setCursor(d.allowed?Qt::ClosedHandCursor:Qt::ForbiddenCursor);
    }else{
        auto& fade=d.draft.fades[side];
        QString hint=side?"Fade out":"Fade in";
        if(kind==Hit::Length){
            const auto clip=audioSpan(lane.audioAt(index),w.clock);
            if(pos.x()!=d.origin.x() || d.moved){
                const int x=pos.x()-d.anchor;
                const int now=alt?Grid{*this,w.clock,d.track}.frame(x):w.clock.frame(tickAt(x));
                const int length=std::clamp(side?clip.end-now:now-clip.first,0,clip.end-clip.first);
                fade.duration=int(std::lround(double(length)*FadeRate/w.clock.rate));
                hint+=QString("   %1 ms").arg(fade.duration*1000./FadeRate,0,'f',1);
                setCursor(Qt::SizeHorCursor);
            }
        }else{
            const int change=(d.origin.y()-pos.y())*2;
            const bool paired=d.mate>=0 && d.other.tension==-fade.tension &&
                              d.other.smooth==fade.smooth && !mods.testFlag(Qt::ControlModifier);
            const bool level=mods.testFlag(Qt::ShiftModifier);
            // Linked motion moves the crossover right on upward motion,
            // regardless of the grabbed side. Shift changes both levels;
            // Ctrl detaches one curve until the pair matches again.
            const int delta=paired && !level && !side?-change:change;
            fade.tension=std::clamp(fade.tension+delta,-100,100);
            if(paired)d.paired.tension=std::clamp(d.other.tension+(level?delta:-delta),-100,100);
            hint+=QString("   %1%").arg(fade.tension);
            setCursor(Qt::SizeVerCursor);
        }
        if(!w.testing && d.draft!=d.original)
            QToolTip::showText(mapToGlobal(pos+QPoint(10,14)),hint,this);
    }
    d.moved=d.draft!=d.original || d.paired!=d.other;
    update();
}
void Arrangement::finishAudio(Qt::KeyboardModifiers mods){
    auto d=*audioDrag;
    audioDrag.reset();QToolTip::hideText();unsetCursor();update();
    auto& lane=w.song.tracks[d.track];
    const auto [kind,index,side,center]=d.hit;
    if(!d.allowed || index>=lane.audioCount() || d.mate>=lane.audioCount())return;
    auto& slot=lane.audioAt(index);
    if(slot.region!=d.original || (d.mate>=0 && lane.audioAt(d.mate).region->fades[1-side]!=d.other))return;
    if(!d.moved && kind!=Hit::Body && mods.testFlag(Qt::AltModifier)){
        if(kind==Hit::Length)d.draft.fades[side]={};
        else {
            d.draft.fades[side].tension=0;
            if(!mods.testFlag(Qt::ControlModifier))d.paired.tension=0;
        }
    }
    if(d.draft!=d.original || d.paired!=d.other)w.edit([&]{
        slot.region=d.draft;
        if(d.mate>=0)lane.audioAt(d.mate).region->fades[1-side]=d.paired;
    });
}
namespace {
void fadeMenu(Arrangement& a,QMenu& items,int t,int i,int side,const LaneFades& map){
    auto& w=a.w;
    const auto& lane=w.song.tracks[t];
    const auto old=*lane.audioAt(i).region;
    auto current=old.fades[side];
    const auto& edge=map.clips[i].edge[side];
    const int mate=edge.partner>=0 && map.clips[edge.partner].edge[1-side].partner==i?edge.partner:-1;
    const auto sideName=side?QStringLiteral("Fade out"):QStringLiteral("Fade in");
    const auto duration=edge.frames*1000./w.clock.rate;
    auto* menu=items.addMenu(sideName+QString("    %1 ms").arg(duration,0,'f',1));
    menu->setObjectName(side?"fadeOutMenu":"fadeInMenu");
    const auto set=[&w,t,i,side,old,mate](AudioFade next,bool link){
        auto& row=w.song.tracks[t];
        if(i>=row.audioCount() || row.audioAt(i).region!=old || mate>=row.audioCount())return;
        w.edit([&]{
            row.audioAt(i).region->fades[side]=next;
            if(mate>=0 && link){
                auto& other=row.audioAt(mate).region->fades[1-side];
                other.smooth=next.smooth;other.tension=-next.tension;
            }
        });
    };
    auto* automatic=menu->addAction("Follow project");
    automatic->setObjectName("fadeAutomatic");
    automatic->setCheckable(true);automatic->setChecked(current.duration<0);
    QObject::connect(automatic,&QAction::triggered,menu,[set,current,duration](bool on)mutable{
        current.duration=on?-1:int(std::lround(duration*FadeRate/1000.));
        set(current,false);
    });
    menu->addAction("Set length…",menu,[&a,sideName,current,set,duration]()mutable{
        bool ok=false;
        const double ms=QInputDialog::getDouble(&a,sideName,"Length (ms)",duration,0.,MaxFade*1000./FadeRate,2,&ok);
        if(ok){current.duration=int(std::lround(ms*FadeRate/1000.));set(current,false);}
    })->setObjectName("fadeLength");
    menu->addAction("Hard cut",menu,[set,current]()mutable{
        current.duration=0;set(current,false);
    })->setObjectName("fadeCut");
    menu->addSeparator();
    auto* smooth=menu->addAction("Smooth (S-curve)");
    smooth->setObjectName("fadeSmooth");
    smooth->setCheckable(true);smooth->setChecked(current.smooth);
    QObject::connect(smooth,&QAction::triggered,menu,[set,current](bool on)mutable{
        current.smooth=on;set(current,true);
    });
    menu->addAction("Linear",menu,[set,current]()mutable{
        current.smooth=false;current.tension=0;set(current,true);
    })->setObjectName("fadeLinear");
    menu->addAction("Reset fade",menu,[set]{set({},true);})->setObjectName("fadeReset");
}
void clipMenu(Arrangement& a,QMenu& menu,int t,int i,const LaneFades& map){
    auto& w=a.w;
    const auto& lane=w.song.tracks[t];
    const auto original=*lane.audioAt(i).region;
    if(lane.audioAt(i).data->source.missing){
        menu.addAction("Locate recording…",&a,[&w,source=lane.audioAt(i).data]{locateRecording(w,source);})
            ->setObjectName("locateAudioClip");
    }else{
        menu.addAction("Edit audio clip…",&a,[&w,t,i]{editAudioClip(w,t,i);})->setObjectName("editAudioClip");
        for(int side:{0,1})fadeMenu(a,menu,t,i,side,map);
        const int next=(map.clips[i].span.endTick+Step-1)/Step*Step;
        auto* copy=menu.addAction("Duplicate audio clip",&a,[&w,t,i,next,original]{
            auto& lane=w.song.tracks[t];
            if(i>=lane.audioCount() || lane.audioAt(i).region!=original)return;
            auto slot=lane.audioAt(i);slot.region->tick=next;
            if(!audioSpan(slot,timelineRange(w.song,Rate,MaxSongTicks)).valid()){
                w.status->setText("Not enough space after this audio clip.");return;
            }
            auto before=std::make_unique<Song>(w.song);
            lane.extraAudio.push_back(std::move(slot));
            if(w.commit(*before))w.arrange->ensureTime(next);
        });
        copy->setObjectName("duplicateAudioClip");copy->setEnabled(next<MaxSongTicks && lane.audioCount()<MaxAudioClips);
    }
    menu.addAction("Remove audio clip",&a,[&w,t,i,original]{
        auto& current=w.song.tracks[t];
        if(i>=current.audioCount() || current.audioAt(i).region!=original)return;
        w.edit([&]{assets::detachAudio(w.song,t,i);});
    })->setObjectName("removeAudioClip");
}
}
void Arrangement::audioMenu(QMenu& menu,int t,QPoint point){
    const auto hit=audioHit(t,point);
    const auto& lane=w.song.tracks[t];
    const LaneFades map(lane,w.clock,w.song.autoCrossfade);
    const int index=hit.index>=0?hit.index:0;
    menu.addSeparator();
    clipMenu(*this,menu,t,index,map);
    QMenu* alternatives=nullptr;
    for(int id:map.order){
        if(id==index || (point.x()>=left() && !audioRect(t,id).contains(point)))continue;
        if(!alternatives)alternatives=menu.addMenu("Other audio clips");
        const auto label=title(w,t,*lane.audioAt(id).region);
        auto* child=alternatives->addMenu(QString("%1   %2").arg(id+1).arg(label).replace("&","&&"));
        clipMenu(*this,*child,t,id,map);
    }
    menu.addSeparator();
}
}
