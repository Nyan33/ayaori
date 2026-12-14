// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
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
    return !w.song.tracks[w.track].sample.data && supportsSlides(w.song,w.track);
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
        auto r=slideRect(note,i).adjusted(1,1,-1,-1);
        bool chosen=note.id==selected && i==activeSlide;
        auto fill=chosen?amber:trackColor[w.track];
        p.setPen(seam);p.setBrush(fill);
        p.drawRoundedRect(r,2,2);
        // A short slide has no label but always retains a readable corner flag.
        int span=std::max(3,std::min({11,r.width()-4,r.height()-4}));
        int x=r.right()-2,y=r.bottom()-2;
        p.setBrush(seam);p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygon{{x-span,y},{x,y-span},{x,y}});
        if(r.width()>36 && r.height()>=11){
            auto caption=note.slides[i].pitch<0?QString("Hold"):pitchName(note.slides[i].pitch);
            text(p,r.adjusted(4,0,-span-3,0),caption,seam,11,true);
        }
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
    int tick=cellAt(point.x())*Step;
    for(auto& n:clip.notes)if(n.id==selected && tick>=n.tick && tick<n.tick+n.length){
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
        return std::clamp(cellAt(x)*Step-original.tick,0,original.length-Step);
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
            b=std::clamp(b,lo,hi-Step);
            n.slides.insert(n.slides.begin()+i,Slide{std::min(a,b),std::abs(a-b)+Step,scale().nearest(pitchAt(point))});
        }else{
            int lo=i?n.slides[i-1].offset+n.slides[i-1].length:0;
            int hi=i+1<int(n.slides.size())?n.slides[i+1].offset:n.length;
            int delta=int(std::lround((point.x()-d.press.x())*double(spanTicks()/Step)/g.width()/step))*step*Step;
            auto& target=n.slides[i];
            if(d.slideOp==Drag::Resize)target.length=std::clamp(target.length+delta,Step,hi-target.offset);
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
    panel.setWindowTitle("Note · "+w.trackTitle(track));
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
    int minimum=Step;
    for(const auto& slide:original.slides)minimum=std::max(minimum,slide.offset+slide.length);
    auto* length=number("Length","noteLength",original.length/Step,minimum/Step,(MaxSongTicks-original.tick)/Step," / 16");
    auto* velocity=number("Velocity","noteVelocity",original.velocity,1,127);
    const auto caps=slideCapabilities(w.song,track);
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
    next.pitch=pitch->currentData().toInt();next.length=length->value()*Step;
    next.velocity=velocity->value();
    if(pan)next.pan=pan->value();
    if(fine)next.fine=fine->value();
    if(next==original)return;
    auto before=std::make_unique<Song>(w.song);
    if(next.length>original.length && !roll.extendThrough(next.tick+next.length))return;
    w.clip().notes[index]=next;
    if(w.commit(*before)){roll.lengths[track][slot]=next.length;roll.velocity=next.velocity;}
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
    if(g.contains(point) && tool!=Glide){
        const int i=hit(point);
        if(i>=0){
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
    auto note=QString("Held note  %1     ·     Start  +%2/16     ·     Length  %3/16")
        .arg(pitchName(n.pitch)).arg(original.offset/Step).arg(original.length/Step);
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
