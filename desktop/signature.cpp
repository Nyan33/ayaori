// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "project_folders.hpp"
#include "window.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPushButton>
#include <algorithm>

namespace ui {
void Window::signature(int at){
    at=std::clamp((at+Step/2)/Step*Step,0,MaxSongTicks-Step);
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
    QSpinBox *initial=nullptr,*minimum=nullptr;
    const int oldMinimum=song.minimumTicks?song.meter.position(song.minimumTicks-1).bar:0;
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
    auto denominator=new Selector;denominator->setObjectName("denominator");denominator->setAccessibleName("Beat unit");
    for(int n:{1,2,4,8,16})denominator->addItem(QString::number(n),n);
    denominator->setCurrentIndex(denominator->findData(existing.denominator));
    row->addWidget(numerator,1);label(row,"/",dim,16);row->addWidget(denominator,1);
    form->addRow("Time signature",row);
    if(!at){
        minimum=new QSpinBox;minimum->setObjectName("minimumBars");
        minimum->setAccessibleName("Minimum arrangement length in bars");
        minimum->setSpecialValueText("Follow last clip");
        minimum->setSuffix(" bars");
        minimum->setToolTip("Longer clips and automation always extend the song. A loop never does.");
        auto setLimit=[&song=this->song,numerator,denominator,minimum]{
            auto draft=song.meter;
            draft.set({0,numerator->value(),denominator->currentData().toInt()});
            minimum->setRange(0,draft.position(MaxSongTicks-1).bar);
        };
        setLimit();minimum->setValue(oldMinimum);
        connect(numerator,&QSpinBox::valueChanged,&d,setLimit);
        connect(denominator,&QComboBox::currentIndexChanged,&d,setLimit);
        form->addRow("Minimum length",minimum);
    }
    std::optional<project::Options> storageOptions;
    if(!at){
        if(file.isEmpty() || song.storage.folder)storageOptions.emplace(box,song.storage);
        else label(box,"Use Save As to enable project folders and backups.",dim,12)->setWordWrap(true);
    }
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
            if(storageOptions){
                song.storage.backup=storageOptions->backup->isChecked();
                song.storage.collect=storageOptions->collect->isChecked();
            }
            song.meter.set({at,numerator->value(),denominator->currentData().toInt()});
            if(minimum && minimum->value()!=oldMinimum){
                const int bar=minimum->value();
                song.minimumTicks=bar==song.meter.position(MaxSongTicks-1).bar
                    ?MaxSongTicks:song.meter.tick({bar+1,1,0});
            }
        }
    });
}
void ruler(QPainter& p,QRect area,int first,int length,const Meter& meter){
    p.save();p.setClipRect(area);
    p.fillRect(area,bed);
    double unit=double(area.width())/length;
    int nextLabel=area.left();
    eachGridMark(meter,first,length,area.width(),[&](int tick,const Signature& signature,int){
        auto pos=meter.position(tick);
        int x=area.x()+int(std::lround((tick-first)*unit));
        bool bar=pos.beat==1 && !pos.part,beat=!pos.part;
        bool marker=signature.tick==tick && (tick!=0 || signature!=Signature{});
        if(!beat && unit*Step<7)return;
        int y=area.y()+(bar?3:beat?area.height()-8:area.height()-4);
        line(p,x,y,x,area.bottom(),marker?amber:beat?grid:slab);
        if(x<nextLabel && !marker)return;
        if(!bar && (!beat || unit*signature.beatTicks()<54))return;
        auto s=QString::number(pos.bar);
        if(!bar)s+="."+QString::number(pos.beat);
        if(marker)s+=QString("  %1/%2").arg(signature.numerator).arg(signature.denominator);
        int w=QFontMetrics(type(12,bar,true)).horizontalAdvance(s)+12;
        auto r=QRect(x+1,area.y()+3,w,area.height()-6);
        if(marker)p.fillRect(r,QColor("#42372b"));
        text(p,r,s,marker?amber:bar?ink:low,12,bar,Qt::AlignCenter,true);
        nextLabel=x+w+2;
    });
    p.restore();
}
}
