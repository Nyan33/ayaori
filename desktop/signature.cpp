// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <algorithm>

namespace ui {
void Window::signature(int at){
    at=std::clamp((at+Step/2)/Step*Step,0,SongTicks-Step);
    const auto existing=song.meter.at(at);
    auto pos=song.meter.position(at);
    QDialog d(this);d.setObjectName("signature");
    d.setWindowTitle(at?"Time signature marker":"Project settings");
    auto box=column(&d,18,14);
    auto title=at?QString("Time signature at %1:%2:%3").arg(pos.bar).arg(pos.beat).arg(pos.part):"Project settings";
    label(box,title,ink,16,true);
    auto form=new QFormLayout;
    form->setHorizontalSpacing(18);form->setVerticalSpacing(12);
    box->addLayout(form);
    QSpinBox* initial=nullptr;
    if(!at){
        initial=new QSpinBox;initial->setRange(60,200);initial->setObjectName("initialBpm");
        initial->setValue(song.bpm);initial->setSuffix(" BPM");
        initial->setEnabled(!song.find(Tempo));
        form->addRow("Starting tempo",initial);
        if(song.find(Tempo))label(box,"Tempo follows the automation clip.",amber,12);
    }
    auto row=new QHBoxLayout;
    auto numerator=new QSpinBox;numerator->setObjectName("numerator");numerator->setRange(1,32);
    numerator->setValue(existing.numerator);numerator->setAccessibleName("Beats per bar");
    auto denominator=new QComboBox;denominator->setObjectName("denominator");denominator->setAccessibleName("Beat unit");
    for(int n:{1,2,4,8,16})denominator->addItem(QString::number(n),n);
    denominator->setCurrentIndex(denominator->findData(existing.denominator));
    row->addWidget(numerator,1);label(row,"/",dim,16);row->addWidget(denominator,1);
    form->addRow("Time signature",row);
    auto hint=label(box,at?"Starts a new bar here. Note positions stay put.":
                    "Right-click the arrangement ruler to change meter during the song.",dim,12);
    hint->setWordWrap(true);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    if(at && existing.tick==at){
        auto remove=buttons->addButton("Remove marker",QDialogButtonBox::DestructiveRole);
        remove->setObjectName("removeMarker");
        connect(remove,&QPushButton::clicked,&d,[&]{d.done(3);});
    }
    box->addWidget(buttons);d.setMinimumWidth(410);
    int result=d.exec();
    if(result==QDialog::Rejected)return;
    edit([&]{
        if(result==3)song.meter.erase(at);
        else{
            if(initial && !song.find(Tempo))song.bpm=initial->value();
            song.meter.set({at,numerator->value(),denominator->currentData().toInt()});
        }
    });
}
void ruler(QPainter& p,QRect area,int first,int length,const Meter& meter){
    p.save();p.setClipRect(area);
    p.fillRect(area,bed);
    double unit=double(area.width())/length;
    int nextLabel=area.left();
    for(int tick=first;tick<first+length;tick+=Step){
        auto pos=meter.position(tick);auto& signature=meter.at(tick);
        int x=area.x()+int((tick-first)*unit);
        bool bar=pos.beat==1 && !pos.part,beat=!pos.part;
        bool marker=signature.tick==tick && (tick!=0 || signature!=Signature{});
        if(!beat && unit*Step<7)continue;
        int y=area.y()+(bar?3:beat?area.height()-8:area.height()-4);
        line(p,x,y,x,area.bottom(),marker?amber:beat?grid:slab);
        if(x<nextLabel && !marker)continue;
        if(!bar && (!beat || unit*signature.beatTicks()<54))continue;
        auto s=QString::number(pos.bar);
        if(!bar)s+="."+QString::number(pos.beat);
        if(marker)s+=QString("  %1/%2").arg(signature.numerator).arg(signature.denominator);
        int w=QFontMetrics(type(12,bar,true)).horizontalAdvance(s)+12;
        auto r=QRect(x+1,area.y()+3,w,area.height()-6);
        if(marker)p.fillRect(r,QColor("#42372b"));
        text(p,r,s,marker?amber:bar?ink:low,12,bar,Qt::AlignCenter,true);
        nextLabel=x+w+2;
    }
    p.restore();
}
}
