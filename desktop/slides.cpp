// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
// The device engine owns pitch support. A build without that API has neither
// a placeholder slide button nor a pitch-bend fallback affecting a chord.
#ifdef AYAORI_HAS_NOTE_SLIDES
#include <algorithm>
#include <cmath>

namespace ui {
bool Roll::canGlide() const {
    return !w.song.tracks[w.track].sample.data && supportsSlides(w.song,w.track);
}
void Roll::paintSlides(QPainter& p,const Clip& clip){
    if(!canGlide())return;
    p.save();p.setRenderHint(QPainter::Antialiasing);
    auto g=gridRect();
    for(auto& note:clip.notes){
        int from=note.pitch;
        for(auto slide:note.slides){
            int x=g.x()+g.width()*(note.tick+slide.offset)/ClipTicks;
            int end=g.x()+g.width()*(note.tick+slide.offset+slide.length)/ClipTicks;
            auto y=[&](int pitch){return noteRect({0,0,Step,pitch,0}).center().y();};
            int target=y(slide.pitch);
            p.setPen(QPen(seam,3));p.drawLine(x,y(from),end,target);
            p.setPen(QPen(amber,1.5));p.drawLine(x,y(from),end,target);
            p.setPen(seam);p.setBrush(amber);
            p.drawPolygon(QPolygon{{x,target+5},{end,target-5},{end,target+5}});
            if(end-x>32)text(p,QRect(end+5,target-10,52,20),noteName(slide.pitch),amber,11,true);
            from=slide.pitch;
        }
    }
    p.restore();
}
bool Roll::startSlide(QPoint point,bool remove){
    auto& clip=w.clip();auto g=gridRect();
    int tick=(point.x()-g.x())*64/g.width()*Step;
    for(auto& n:clip.notes)if(n.id==selected && tick>=n.tick && tick<n.tick+n.length){
        if(remove){
            w.edit([&]{std::erase_if(n.slides,[&](auto s){
                return tick>=n.tick+s.offset&&tick<n.tick+s.offset+s.length;
            });});
        }else{
            drag=Drag{Action::Slide,clip,clip,w.track,w.slot,w.song.nextId,n,point};
            updateSlide(point);update();
        }
        return true;
    }
    if(hit(point)<0){
        w.status->setText("Select the source note first, then draw within its length.");return true;
    }
    return false;
}
void Roll::updateSlide(QPoint point){
    auto& d=*drag;
    auto& original=d.anchor;
    auto g=gridRect();
    auto offset=[&](int x){
        return std::clamp((x-g.x())*64/g.width()*Step-original.tick,0,original.length-Step);
    };
    int a=offset(d.press.x()),b=offset(point.x());
    Slide next{std::min(a,b),std::abs(a-b)+Step,pitchAt(point)};
    for(auto& n:d.draft.notes)if(n.id==original.id){
        n.slides=original.slides;
        std::erase_if(n.slides,[&](auto s){
            return s.offset<next.offset+next.length && next.offset<s.offset+s.length;
        });
        auto it=std::lower_bound(n.slides.begin(),n.slides.end(),next.offset,[](auto s,int t){return s.offset<t;});
        n.slides.insert(it,next);return;
    }
}
}
#endif
