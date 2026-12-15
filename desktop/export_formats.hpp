// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "bounce.hpp"
#include "selector.hpp"
#include "studio_switch.hpp"
#include <QGridLayout>
#include <QToolButton>

namespace ui {
class FormatFold final:public QToolButton {
public:
    explicit FormatFold(QString format){
        setCheckable(true);setChecked(true);setCursor(Qt::ArrowCursor);
        setFixedSize(32,34);setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(format+" settings");setToolTip("Show or collapse "+format+" settings");
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        if(!isEnabled())p.setOpacity(.48);
        drawKeycap(p,rect().adjusted(1,2,-1,-2),isDown(),false,underMouse(),hasFocus());
        const auto center=QPointF(width()/2.,height()/2.+(isDown()?1.:0.));
        p.translate(center);if(isChecked())p.rotate(90);
        p.setPen(QPen(ink,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{-2.5,-4.5},{2.,0.},{-2.5,4.5}});
    }
};
class ExportFormats final:public QWidget {
    struct Strip {
        StudioSwitch* power;
        FormatFold* fold;
        QWidget* controls;
    };
    std::array<Strip,bounce::FormatCount> strips{};
    Selector *flacBits,*level,*mp3Kbps,*mode,*opusKbps;
    StudioSwitch* tags;
    QLabel* rateHint;
public:
    Selector* wav;
    std::function<void()> changed;
    explicit ExportFormats(bool hasTags){
        using namespace bounce;
        auto* stack=column(this,0,6);
        auto* grid=new QGridLayout;grid->setHorizontalSpacing(12);grid->setVerticalSpacing(4);
        grid->setColumnStretch(0,1);grid->setColumnStretch(1,1);stack->addLayout(grid);
        QStringList absent;
        constexpr std::array ids{"Wav","Flac","Mp3","Opus"};
        for(int i=0;i<FormatCount;++i){
            const QString display=i==Opus?"Opus":names[i];
            auto* section=new QWidget;grid->addWidget(section,i/2,i%2,Qt::AlignTop);
            auto* bank=column(section,0,2);
            auto* header=new QHBoxLayout;header->setSpacing(1);bank->addLayout(header);
            auto* sw=new StudioSwitch("enable"+QString(ids[i]),display);sw->setChecked(i==Wave);
            sw->setAccessibleName(names[i]);
            auto* fold=new FormatFold(names[i]);fold->setObjectName("settings"+QString(ids[i]));
            auto* settings=new QWidget;bank->addWidget(settings);
            strips[i]={sw,fold,settings};
            header->addWidget(sw,1);header->addWidget(fold);
            const auto problem=codecProblem(Format(i),codecRoot());
            if(!problem.isEmpty()){
                sw->setEnabled(false);sw->setToolTip(problem);sw->setAccessibleDescription(problem);absent<<display;
            }
            auto* options=column(settings,2,5);
            auto combo=[&](QString id,QString title){
                auto* c=new Selector;c->setObjectName(id);c->setAccessibleName(title);c->setToolTip(title);
                c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);c->setMinimumWidth(90);
                options->addWidget(c);connect(c,&QComboBox::currentIndexChanged,this,[this]{if(changed)changed();});
                return c;
            };
            auto bitrate=[&](Selector* c,std::initializer_list<int> values,int initial){
                for(auto n:values)c->addItem(QString::number(n)+" kbps",n);
                c->setCurrentIndex(c->findData(initial));
            };
            if(i==Wave){
                wav=combo("format","WAV bit depth");wav->addItems({"16-bit PCM","24-bit PCM","32-bit float"});
                wav->setCurrentIndex(1);
            }else if(i==Flac){
                flacBits=combo("flacDepth","FLAC bit depth");flacBits->addItem("16-bit PCM",16);flacBits->addItem("24-bit PCM",24);
                flacBits->setCurrentIndex(1);
                level=combo("flacLevel","FLAC compression level");
                for(int n=0;n<=8;++n)level->addItem("Level "+QString::number(n),n);
                level->setCurrentIndex(5);
            }else if(i==Mp3){
                mp3Kbps=combo("mp3Rate","MP3 bitrate");bitrate(mp3Kbps,{128,160,192,256,320},256);
                mode=combo("mp3Mode","MP3 rate control");mode->addItems({"Constant · CBR","Average · ABR"});
            }else{
                opusKbps=combo("opusRate","Ogg Opus bitrate");bitrate(opusKbps,{48,64,96,128,160,192,256,320,512},160);
            }
            auto update=[this,sw,fold,settings]{
                fold->setEnabled(sw->isChecked());
                settings->setVisible(sw->isChecked() && fold->isChecked());
                if(changed)changed();
            };
            connect(sw,&QCheckBox::toggled,this,update);connect(fold,&QToolButton::toggled,this,update);update();
        }
        if(!absent.empty()){
            auto* note=label(stack,"Local encoder unavailable: "+absent.join(", ")+".",dim,12);
            note->setObjectName("missingCodecs");note->setWordWrap(true);
        }
        rateHint=label(stack,{},dim,12);rateHint->setObjectName("codecRate");rateHint->setWordWrap(true);
        auto* row=new QHBoxLayout;stack->addLayout(row);
        tags=new StudioSwitch("includeTags","Include metadata");row->addWidget(tags);
        tags->setEnabled(hasTags);tags->setChecked(hasTags);
        tags->setToolTip("Use Project Info tags and cover. Private notes stay in Studio.");
        connect(tags,&QCheckBox::toggled,this,[this]{if(changed)changed();});
        row->addStretch(1);label(row,hasTags?"From Project Info":"Add tags with F11",dim,12);
    }
    bounce::Formats selection() const{
        bounce::Formats f;
        for(int i=0;i<bounce::FormatCount;++i)f.enabled[i]=strips[i].power->isChecked();
        f.flacBits=flacBits->currentData().toInt();f.level=level->currentData().toInt();
        f.mp3Kbps=mp3Kbps->currentData().toInt();f.average=mode->currentIndex()==1;
        f.opusKbps=opusKbps->currentData().toInt();f.includeTags=tags->isChecked();
        return f;
    }
    void updateRate(int rate){
        const auto formats=selection();
        QStringList names;
        if(rate>48000 && formats.enabled[bounce::Mp3])names<<"MP3";
        if(rate!=48000 && formats.enabled[bounce::Opus])names<<"Ogg Opus";
        rateHint->setText(names.join(" + ")+" output: 48 kHz. The selected range stays the same.");
        rateHint->setVisible(!names.isEmpty());
    }
};
}
