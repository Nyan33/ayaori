// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QSlider>
#include <QPushButton>

namespace ui {
class Mixer::QSliderType : public QSlider {
public:
    QSliderType():QSlider(Qt::Vertical){}
    QLabel* valueText=nullptr;
    QPushButton* mute=nullptr;
    std::optional<Song> before;
};
Mixer::Mixer(Window& w):Pane(w) {
    auto box=row(this,18,12);box->addStretch();
    for(int i=0;i<3;i++){
        auto strip=new QWidget;strip->setMaximumWidth(228);
        strip->setMinimumWidth(145);
        strip->setStyleSheet("QWidget#strip{background:#2b3037; border:1px solid #111419;border-radius:4px;}");
        strip->setObjectName("strip");
        auto layout=column(strip,16,16);
        auto title=label(layout,trackName[i],trackColor[i],16,true);title->setAlignment(Qt::AlignCenter);
        auto f=faders[i]=new QSliderType;
        f->setAccessibleName(trackName[i]+" gain");f->setRange(0,100);f->setObjectName("gain"+QString::number(i));
        f->valueText=label(layout,"",ink,14,true,true);f->valueText->setAlignment(Qt::AlignCenter);
        layout->addWidget(f,1,Qt::AlignHCenter);
        f->mute=new QPushButton("Mute");f->mute->setCheckable(true);layout->addWidget(f->mute);
        connect(f->mute,&QPushButton::clicked,this,[&w,i]{w.mute(i);});
        connect(f,&QSlider::sliderPressed,this,[&w,f]{f->before=w.song;});
        connect(f,&QSlider::valueChanged,this,[&w,f,i](int value){
            if(w.song.find({Param::Gain,i+1}))return;
            if(f->before){w.song.tracks[i].gain=value;w.publish();}
            else w.edit([&]{w.song.tracks[i].gain=value;});
        });
        connect(f,&QSlider::sliderReleased,this,[&w,f]{
            if(f->before){w.commit(*f->before);f->before.reset();}
        });
        w.automationMenu(f,{Param::Gain,i+1});w.automationMenu(f->mute,{Param::Mute,i+1});
        box->addWidget(strip,1);
    }
    box->addStretch();
}
void Mixer::sync(){
    for(int i=0;i<3;++i){
        auto f=faders[i];QSignalBlocker b(f);
        Target g{Param::Gain,i+1};
        bool autoGain=w.song.find(g)!=nullptr;
        f->setValue(w.song.value(g,w.tick()));
        f->valueText->setText(QString("%1%").arg(f->value())+(autoGain?"  • Auto":""));
        f->mute->setChecked(w.song.value({Param::Mute,i+1},w.tick()));
        f->mute->setStyleSheet(f->mute->isChecked()?"background:#ffb85a;color:#191c20":"");
    }
}
}
