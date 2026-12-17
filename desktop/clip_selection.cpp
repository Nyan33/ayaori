// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "../project_assets.hpp"
#include <QApplication>
#include <QPainter>
#include <algorithm>
#include <memory>

namespace ui {
bool Arrangement::clipSelected(const ClipRef& ref) const {
    return std::find(clips.begin(),clips.end(),ref)!=clips.end();
}
QRect Arrangement::clipBounds(const ClipRef& ref) const {
    const auto& tr=w.song.tracks[ref.track];
    if(!tr.active || tr.isAudio()!=ref.audio)return {};
    if(ref.audio){
        if(ref.index>=tr.audioCount() || tr.clips[0].id!=ref.id)return {};
        return audioRect(ref.track,ref.index);
    }
    const auto& clip=tr.clips[ref.index];
    return clip.id==ref.id && !clip.notes.empty()?cell(ref.track,ref.index):QRect{};
}
Arrangement::ClipSet Arrangement::clipsIn(QRect bounds) const {
    ClipSet set;
    for(const auto& row:rows){
        if(row.target)continue;
        const auto& tr=w.song.tracks[row.track];
        const bool audio=tr.isAudio();
        for(int i=0;i<(audio?tr.audioCount():2);++i){
            ClipRef item{row.track,i,audio,tr.clips[audio?0:i].id};
            if(clipBounds(item).intersects(bounds))set.push_back(item);
        }
    }
    return set;
}

bool Arrangement::selectionPress(QPoint pos,Qt::KeyboardModifiers mods){
    if(pos.x()<left() || pos.y()<head() || pos.y()>=bottom())return false;
    const int row=rowAt(pos.y());
    if(row>=0 && rows[row].target)return false; // automation owns its own points
    const bool ctrl=mods.testFlag(Qt::ControlModifier),shift=mods.testFlag(Qt::ShiftModifier);
    std::optional<ClipRef> hit;
    bool edge=false;
    if(row>=0){
        const int t=rows[row].track;
        const auto& tr=w.song.tracks[t];
        if(tr.isAudio()){
            const auto body=audioHit(t,pos);
            if(body.index>=0){
                if(body.kind!=AudioHit::Body)return false; // preserve Ctrl/Shift fade gestures
                hit=ClipRef{t,body.index,true,tr.clips[0].id};
            }
        }else{
            const int s=slotAt(t,pos.x());
            if(s>=0 && !tr.clips[s].notes.empty()){
                hit=ClipRef{t,s,false,tr.clips[s].id};
                const auto r=cell(t,s);
                edge=r.right()-pos.x()<std::min(w.prefs.touch?18:8,r.width()/3);
                if(edge && !ctrl){clips={*hit};return false;} // Shift+edge repeats visible part
            }
        }
    }
    selectedId=0;
    if(!hit){
        if(row>=0 && !ctrl && !shift && !selectClips->isChecked()){
            const int t=rows[row].track;
            const int s=w.song.tracks[t].isAudio()?0:slotAt(t,pos.x());
            w.select(t,s<0?w.slot:s);
        }
        clipBox=ClipBox{pos,pos,shift};
        update();return true;
    }
    const auto ref=*hit;
    if(ctrl || shift){
        clipBox=ClipBox{pos,pos,shift,ref};
        update();return true;
    }
    if(selectClips->isChecked() && !clipSelected(ref)){
        clipBox=ClipBox{pos,pos,false};update();return true;
    }
    if(!clipSelected(ref))clips={ref};
    if(clips.size()>1){
        w.select(ref.track,ref.audio?0:ref.index);
        groupMove=GroupMove{std::make_unique<Song>(w.song),tickAt(pos.x())};
        update();return true;
    }
    return false; // keep the existing single-body move / trim preview
}

bool Arrangement::applySelection(Song& song,int delta,int trackDelta,ClipSet* moved) const{
    auto ordered=clips;
    // Process the furthest destination first so that stacked rows can move
    // through one another without overwriting a source that is still needed.
    std::sort(ordered.begin(),ordered.end(),[&](const auto& a,const auto& b){
        return a.track!=b.track?(trackDelta>0?a.track>b.track:a.track<b.track):a.index>b.index;
    });
    for(const auto& item:ordered){
        const int t=item.track,i=item.index;
        const int targetRow=rowFor(t)+trackDelta;
        if(targetRow<0 || targetRow>=int(rows.size()) || rows[targetRow].target)return false;
        const int target=rows[targetRow].track;
        auto& from=song.tracks[t];
        auto& to=song.tracks[target];
        if(!from.active || !to.active || item.audio!=from.isAudio() || item.audio!=to.isAudio())return false;
        if(item.audio){
            if(i>=from.audioCount() || from.clips[0].id!=item.id)return false;
            auto& current=from.audioAt(i);
            if(current.data->source.missing)return false;
            const int tick=current.region->tick+delta;
            if(tick<0 || tick>=MaxSongTicks)return false;
            current.region->tick=tick;
            int destination=i;
            if(trackDelta){
                destination=to.audioCount();
                if(!destination){to.sample=current;to.emptyAudio=false;}
                else to.extraAudio.push_back(current);
                if(from.extraAudio.empty()){from.sample={};from.emptyAudio=true;}
                else{
                    if(!i)from.sample=from.extraAudio.front();
                    from.extraAudio.erase(from.extraAudio.begin()+std::max(0,i-1));
                }
            }
            if(moved)moved->push_back({target,destination,true,to.clips[0].id});
        }else{
            if(from.clips[i].id!=item.id || from.clips[i].notes.empty())return false;
            const int start=from.start(i)+delta;
            if(start<0 || start>MaxSongTicks-from.placements[i].length)return false;
            int destination=i;
            if(trackDelta){
                if(!to.clips[destination].notes.empty())destination=1-i;
                if(!to.clips[destination].notes.empty())return false;
                // Keep source, placement and event IDs intact, including
                // links. The empty slot donates its unique ID in exchange.
                std::swap(to.clips[destination],from.clips[i]);
                to.placements[destination]=from.placements[i];
                from.placements[i]={};
            }
            to.placements[destination].first=start;
            if(moved)moved->push_back({target,destination,false,item.id});
        }
    }
    return song.valid();
}
void Arrangement::selectionDraft(QPoint pos){
    pointer=pos;
    if(scrub){
        int at=tickAt(pos.x(),1);
        const int grid=tickAt(pos.x());
        if(pos.x()==xAt(grid))at=grid;
        const int target=std::min(page.end()-1,at);
        if(w.tick()!=target)w.seek(target);
        return;
    }
    if(clipBox){clipBox->last=pos;update();return;}
    if(!groupMove)return;
    auto& d=*groupMove;
    const int row=rowAt(pos.y());
    const int vertical=row<0?0:row-rowAt(press.y());
    const int delta=tickAt(pos.x())-d.anchor;
    if(vertical==d.trackDelta && delta==d.delta)return;
    d.trackDelta=vertical;d.delta=delta;
    auto preview=std::make_unique<Song>(*d.before);
    d.valid=(!vertical && !delta) || applySelection(*preview,delta,vertical);
    setCursor(d.valid?Qt::ClosedHandCursor:Qt::ForbiddenCursor);
    update();
}
void Arrangement::selectionRelease(QPoint pos){
    selectionDraft(pos);
    if(clipBox && clipBox->toggle && (pos-clipBox->start).manhattanLength()<QApplication::startDragDistance()){
        const auto ref=*clipBox->toggle;
        if(clipSelected(ref))std::erase(clips,ref);
        else clips.push_back(ref);
    }else if(clipBox){
        const auto area=QRect(clipBox->start,pos).normalized().intersected({left(),head(),span(),bottom()-head()});
        auto set=clipsIn(area);
        if(clipBox->additive)for(auto ref:clips)
            if(std::find(set.begin(),set.end(),ref)==set.end())set.push_back(ref);
        clips=std::move(set);
    }
    if(groupMove){
        auto d=std::move(*groupMove);
        groupMove.reset();
        if((d.delta || d.trackDelta) && w.song==*d.before){
            ClipSet moved;
            if(d.valid && applySelection(w.song,d.delta,d.trackDelta,&moved)){
                if(w.commit(*d.before)){
                    clips=std::move(moved);
                    if(!clips.empty()){
                        const auto ref=clips.front();
                        w.select(ref.track,ref.audio?0:ref.index);
                    }
                }
            }else{
                w.song=*d.before;
                w.status->setText("Move cancelled. Choose compatible tracks and free space for the entire selection.");
            }
        }
    }
    scrub=false;clipBox.reset();unsetCursor();update();
}
void Arrangement::drawSelection(QPainter& p){
    if(clips.empty() && !clipBox)return;
    p.save();
    p.setClipRect(QRect(left(),head(),span(),bottom()-head()),Qt::IntersectClip);
    auto outline=[&](QRect r,QColor color,bool fill=false){
        if(r.isEmpty())return;
        if(fill){auto tint=color;tint.setAlpha(50);p.fillRect(r,tint);}
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(13,15,20,190),3));p.drawRect(r.adjusted(1,1,-2,-2));
        p.setPen(QPen(color,1.5));p.drawRect(r.adjusted(1,1,-2,-2));
    };
    if(!clipBox || clipBox->additive)for(const auto& c:clips){
        auto r=clipBounds(c);
        if(groupMove && (groupMove->delta || groupMove->trackDelta)){
            auto& d=*groupMove;
            const int t=rowFor(c.track);
            const int shift=band(t+d.trackDelta).top()-band(t).top();
            r.translate(xAt(page.first+d.delta)-left(),shift);
            outline(r,d.valid?amber:red,true);
        }else outline(r,QColor("#fffdf8"));
    }
    if(clipBox){
        const auto bounds=QRect(clipBox->start,clipBox->last).normalized();
        for(auto c:clipsIn(bounds))outline(clipBounds(c),amber,true);
        auto tint=amber;tint.setAlpha(30);p.fillRect(bounds,tint);
        p.setBrush(Qt::NoBrush);p.setPen(QPen(amber,1,Qt::DashLine));
        p.drawRect(bounds.adjusted(0,0,-1,-1));
    }
    p.restore();
}
void Arrangement::removeSelected(){
    if(selectedId){w.removeAutomation(selectedId);return;}
    if(clips.empty() || selectionGesture() || block || audioDrag || curve || range)return;
    auto before=std::make_unique<Song>(w.song);
    auto ordered=clips;
    std::sort(ordered.begin(),ordered.end(),[](const auto& a,const auto& b){return a.index>b.index;});
    for(auto c:ordered){
        const auto& tr=w.song.tracks[c.track];
        if(tr.clips[c.audio?0:c.index].id!=c.id || !(c.audio?
            assets::detachAudio(w.song,c.track,c.index):assets::detachPattern(w.song,c.track,c.index))){
            w.song=*before;return;
        }
    }
    if(w.commit(*before))clips.clear();
    update();
}
}
