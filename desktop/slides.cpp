// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
#include "group_paint.hpp"
// Never substitute a channel bend: slides target one retained voice only.
#ifdef AYAORI_HAS_NOTE_SLIDES
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QMouseEvent>
#include <QPushButton>
#include <algorithm>
#include <cmath>

namespace ui {
bool Roll::canGlide() const {
    // A pitched sampler uses Tone::glide just like a native oscillator.
    // A placed audio region is not a sampler instrument.
    return !w.song.tracks[w.track].isAudio() && supportsSlides(w.song,w.track);
}
static int pitchThrough(const Note& n,int i){
    while(i>=0 && n.slides[i].pitch<0)--i;
    return i<0?n.pitch:n.slides[i].pitch;
}
QRect Roll::slideRect(const Note& n,int i) const {
    auto& s=n.slides[i];
    return noteRect({0,n.tick+s.offset,s.length,pitchThrough(n,i),0});
}
void Roll::paintSlides(QPainter& p,const Clip& clip){
    if(!canGlide())return;
    p.save();p.setRenderHint(QPainter::Antialiasing);
    for(auto& note:clip.notes)for(int i=0;i<int(note.slides.size());++i){
        auto r=slideRect(note,i).intersected(gridRect().adjusted(-8,0,8,0));
        if(r.isEmpty())continue;
        if(r.width()>3 && r.height()>3)r.adjust(1,1,-1,-1);
        const auto caption=note.slides[i].pitch<0?QString("Hold"):pitchName(note.slides[i].pitch);
        paintGroupNote(p,r,note.colorGroup,caption,true,note.id==selected && i==activeSlide);
    }
    p.restore();
}
std::optional<Roll::SlideHit> Roll::hitSlide(QPoint pt) const {
    if(!canGlide()||!gridRect().contains(pt))return {};
    const auto& notes=w.clip().notes;
    for(int k=int(notes.size())-1;k>=0;--k){
        auto& n=notes[k];
        for(int i=int(n.slides.size())-1;i>=0;--i){
            auto r=slideRect(n,i);
            if(r.contains(pt))return SlideHit{k,i,r.right()-pt.x()<std::min(7,r.width()/3)};
        }
    }
    return {};
}
bool Roll::startSlide(QPoint point,bool remove){
    auto& clip=w.clip();
    if(auto h=hitSlide(point)){
        auto& n=clip.notes[h->note];
        selected=n.id;activeSlide=h->index;
        if(remove){removeSelected();return true;}
        drag=Drag{Action::Slide,clip,clip,w.track,w.slot,w.song.nextId,n,point};
        drag->slideOp=h->edge?Drag::Resize:Drag::Move;
        drag->slideIndex=h->index;
        update();return true;
    }
    if(tool!=Glide)return false;
    // Do not erase an unrelated source because the user missed the target.
    if(remove)return true;
    if(hit(point)>=0)return false;
    const int tick=noteTickAt(point.x());
    for(auto& n:clip.notes)if(n.id==selected && !n.slideNote && tick>=n.tick && tick<n.tick+n.length){
        if(scale().command(n.pitch) || scale().command(pitchAt(point))){
            w.status->setText("Command notes cannot take a pitch slide.");return true;
        }
        // A slide can't silently overwrite another one on the same voice.
        for(auto& s:n.slides)if(tick>=n.tick+s.offset && tick<n.tick+s.offset+s.length){
            w.status->setText("Drag the existing slide or resize its right edge first.");return true;
        }
        drag=Drag{Action::Slide,clip,clip,w.track,w.slot,w.song.nextId,n,point};
        updateSlide(point);update();return true;
    }
    w.status->setText("Select a held note, then draw inside its time span.");return true;
}
void Roll::updateSlide(QPoint point){
    auto& d=*drag;
    const auto& original=d.anchor;
    auto g=gridRect();
    auto offset=[&](int x){
        return std::clamp(noteTickAt(x)-original.tick,0,original.length-1);
    };
    for(auto& n:d.draft.notes)if(n.id==original.id){
        n.slides=original.slides;
        int i=d.slideIndex;
        if(d.slideOp==Drag::Add){
            int a=offset(d.press.x()),b=offset(point.x());
            i=int(std::lower_bound(n.slides.begin(),n.slides.end(),a,
                [](const auto& s,int t){return s.offset<t;})-n.slides.begin());
            int lo=i?n.slides[i-1].offset+n.slides[i-1].length:0;
            int hi=i<int(n.slides.size())?n.slides[i].offset:n.length;
            if(a<lo || a>=hi)return;
            b=std::clamp(b,lo,hi-1);
            const int end=std::min(hi,std::max(a,b)+std::min(Step,snapTicks(n.tick+a)));
            n.slides.insert(n.slides.begin()+i,Slide{std::min(a,b),end-std::min(a,b),scale().nearest(pitchAt(point))});
        }else{
            int lo=i?n.slides[i-1].offset+n.slides[i-1].length:0;
            int hi=i+1<int(n.slides.size())?n.slides[i+1].offset:n.length;
            const int unit=snapTicks(original.tick);
            int delta=int(std::lround((point.x()-d.press.x())*double(spanTicks())/g.width()/unit))*unit;
            auto& target=n.slides[i];
            if(d.slideOp==Drag::Resize)target.length=std::clamp(target.length+delta,std::min({Step,unit,target.length}),hi-target.offset);
            else{
                target.offset=std::clamp(target.offset+delta,lo,hi-target.length);
                int transpose=pitchAt(point)-pitchAt(d.press);
                if(transpose)target.pitch=scale().drag(pitchThrough(n,i),transpose);
            }
        }
        activeSlide=i;
        return;
    }
}
namespace {
void editNote(Roll& roll,int index){
    auto& w=roll.w;
    const auto source=w.clip();
    const auto& original=source.notes[index];
    const int track=w.track,slot=w.slot;
    QDialog panel(&w);
    panel.setObjectName("noteProperties");
    panel.setWindowTitle((original.slideNote?"Slide to · ":"Note · ")+w.trackTitle(track)+
                        QString(" · Group %1").arg(original.colorGroup+1));
    auto layout=column(&panel,16,12);
    auto form=new QFormLayout;
    form->setHorizontalSpacing(24);form->setVerticalSpacing(8);
    layout->addLayout(form);
    auto* pitch=new Selector;
    pitch->setObjectName("notePitch");pitch->setAccessibleName("Pitch");
    for(int key=LowestKey;key<=HighestKey;++key)pitch->addItem(roll.pitchName(key)+"    ·    "+QString::number(key),key);
    pitch->setCurrentIndex(pitch->findData(original.pitch));form->addRow("Pitch",pitch);
    auto number=[&](QString label,QString id,int value,int low,int high,QString unit={}){
        auto* n=new QSpinBox;n->setObjectName(id);n->setAccessibleName(label);n->setRange(low,high);
        n->setSuffix(unit);n->setValue(value);form->addRow(label,n);return n;
    };
    int minimum=1;
    for(const auto& slide:original.slides)minimum=std::max(minimum,slide.offset+slide.length);
    auto* length=number("Length","noteLength",original.length,minimum,MaxSongTicks-original.tick," ticks");
    length->setToolTip("960 ticks = quarter · 1920 = half · 3840 = whole");
    auto* quick=new Selector;
    quick->setObjectName("noteDuration");
    quick->addItem("Custom",0);
    for(int denominator:{1,2,4,8,16,32,64,128}){
        const int ticks=4*PPQ/denominator;
        if(ticks>=minimum && ticks<=length->maximum())
            quick->addItem(QString("1/%1").arg(denominator),ticks);
    }
    const auto refresh=[=](int n){quick->setCurrentIndex(std::max(0,quick->findData(n)));};
    refresh(length->value());
    QObject::connect(length,&QSpinBox::valueChanged,quick,refresh);
    QObject::connect(quick,&QComboBox::activated,length,[=](int index){
        if(index>0)length->setValue(quick->itemData(index).toInt());
        else {length->setFocus();length->selectAll();}
    });
    form->addRow("Note value",quick);
    const auto caps=slideCapabilities(w.song,track);
    auto* velocity=original.slideNote && !caps.volume?nullptr:
        number(original.slideNote?"Target level":"Velocity","noteVelocity",original.velocity,original.slideNote?0:1,127);
    auto* pan=caps.pan?number("Pan","notePan",original.pan,-100,100," %"):nullptr;
    auto* fine=caps.fine?number("Fine pitch","noteFine",original.fine,-1200,1200," ct"):nullptr;
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&panel,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&panel,&QDialog::reject);
    panel.setMinimumWidth(280);
    // Do not keep a vector reference across a modal loop or apply a draft
    // to a different placement after an asynchronous project change.
    if(panel.exec()!=QDialog::Accepted || w.track!=track || w.slot!=slot || w.clip()!=source)return;
    auto next=original;
    next.pitch=pitch->currentData().toInt();next.length=length->value();
    if(velocity)next.velocity=velocity->value();
    if(pan)next.pan=pan->value();
    if(fine)next.fine=fine->value();
    if(next==original)return;
    auto before=std::make_unique<Song>(w.song);
    if(next.length>original.length && !roll.extendThrough(next.tick+next.length))return;
    w.clip().notes[index]=next;
    if(w.commit(*before) && !next.slideNote){roll.lengths[track][slot]=next.length;roll.velocity=next.velocity;}
}
}
void Roll::mouseDoubleClickEvent(QMouseEvent* e){
    const auto g=gridRect();
    const auto& placement=w.song.tracks[w.track].placements[w.slot];
    const int edge=xAt(placement.source);
    if(e->button()==Qt::LeftButton && e->position().y()<g.top() &&
       std::abs(e->position().x()-edge)<11 && placement.source<placement.length && placement.source<ClipTicks){
        cancel();fullLength=!fullLength;customZoom=false;pan(0);updatePointer(e->position().toPoint());return;
    }
    const auto point=e->position().toPoint();
    if(e->button()!=Qt::LeftButton || tool==Erase)return;
    if(auto h=hitSlide(point)){
        cancel();selected=w.clip().notes[h->note].id;activeSlide=h->index;
        slideProperties(h->note,h->index);w.sync();return;
    }
    if(g.contains(point)){
        const int i=hit(point);
        if(i>=0 && (tool!=Glide || w.clip().notes[i].slideNote)){
            cancel();selected=w.clip().notes[i].id;activeSlide=-1;
            editNote(*this,i);w.sync();return;
        }
    }
    mousePressEvent(e);
}
void Roll::slideProperties(int k,int i){
    auto& n=w.clip().notes[k];
    auto original=n.slides[i];
    QDialog d(&w);
    d.setObjectName("slideProperties");d.setWindowTitle("Slide properties");
    auto box=column(&d,20,13);
    label(box,QString("Slide from %1").arg(pitchName(pitchThrough(n,i-1))),ink,17,true);
    auto note=QString("Held note  %1     ·     Start  +%2 ticks     ·     Length  %3 ticks")
        .arg(pitchName(n.pitch)).arg(original.offset).arg(original.length);
    label(box,note,dim,12);
    auto grid=new QGridLayout;grid->setHorizontalSpacing(14);grid->setVerticalSpacing(9);
    grid->setColumnStretch(1,1);box->addLayout(grid);
    struct Field {
        QCheckBox* toggle=nullptr; QSpinBox* number=nullptr;
        std::optional<int> get()const{
            return toggle && toggle->isChecked()?std::optional<int>{number->value()}:std::nullopt;
        }
    };
    int rowIndex=0;
    auto field=[&](QString name,QString id,int min,int max,std::optional<int> value,int previous,QString suffix={}){
        auto use=new QCheckBox(name);use->setChecked(value.has_value());
        use->setObjectName(id+"Use");grid->addWidget(use,rowIndex,0);
        auto spin=new QSpinBox;spin->setRange(min,max);spin->setValue(value.value_or(previous));
        spin->setObjectName(id);spin->setAccessibleName(name);spin->setSuffix(suffix);
        spin->setEnabled(use->isChecked());grid->addWidget(spin,rowIndex,1);
        connect(use,&QCheckBox::toggled,spin,&QWidget::setEnabled);
        auto readout=new QLabel;readout->setMinimumWidth(55);grid->addWidget(readout,rowIndex++,2);
        auto refresh=[=,this]{
            int v=spin->value();
            readout->setText(!use->isChecked()?"Inherit":id=="pitch"?pitchName(v):
                             id=="pan"?(v<0?"Left":v>0?"Right":"Centre"):
                             id=="volume"?(v?"Level":"Silent"):"Cents");
            readout->setStyleSheet(use->isChecked()?"color:#ffb85a":"color:#929aa6");
        };
        connect(use,&QCheckBox::toggled,&d,refresh);connect(spin,&QSpinBox::valueChanged,&d,refresh);
        refresh();return Field{use,spin};
    };
    Field pitch,fine,pan,volume;
#ifdef AYAORI_HAS_SLIDE_EXPRESSION
    const auto caps=slideCapabilities(w.song,w.track);
    int prevFine=n.fine,prevPan=n.pan,prevVolume=n.velocity;
    for(int j=0;j<i;++j){
        prevFine=n.slides[j].fine.value_or(prevFine);prevPan=n.slides[j].pan.value_or(prevPan);
        prevVolume=n.slides[j].volume.value_or(prevVolume);
    }
    std::optional<int> pitchValue;
    if(original.pitch>=0)pitchValue=original.pitch;
    if(caps.pitch)pitch=field("Pitch","pitch",LowestKey,HighestKey,pitchValue,pitchThrough(n,i-1));
    if(caps.fine)fine=field("Fine pitch","fine",-1200,1200,original.fine,prevFine);
    if(caps.pan)pan=field("Pan","pan",-100,100,original.pan,prevPan," %");
    if(caps.volume)volume=field("Volume","volume",0,127,original.volume,prevVolume);
#else
    pitch=field("Pitch","pitch",LowestKey,HighestKey,original.pitch,n.pitch);
    pitch.toggle->setEnabled(false);
#endif
    label(box,"Unchecked targets keep their previous values.",dim,12);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    box->addWidget(buttons);
    auto validate=[&]{buttons->button(QDialogButtonBox::Ok)->setEnabled(
        pitch.get()||fine.get()||pan.get()||volume.get());};
    for(auto item:{pitch,fine,pan,volume})if(item.toggle)connect(item.toggle,&QCheckBox::toggled,&d,validate);
    validate();connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    d.setMinimumWidth(380);
    if(d.exec()!=QDialog::Accepted)return;
    w.edit([&]{
        auto& v=n.slides[i];
        v.pitch=pitch.get().value_or(-1);
#ifdef AYAORI_HAS_SLIDE_EXPRESSION
        v.fine=fine.get();v.pan=pan.get();v.volume=volume.get();
#endif
    });
}
}
#endif
