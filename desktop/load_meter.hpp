// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_load.hpp"
#include "controls.hpp"
#include <cmath>

namespace ui {
// Same recessed finish as the time counter: a reading, not a clickable
// switch. The bar is current average and the hairline is the session peak.
class LoadMeter final : public QWidget {
    AudioLoad::Reading sample;
    QString value;
public:
    LoadMeter(){
        setObjectName("audioLoad");
        setAccessibleName("Audio processing load");
        setCursor(Qt::ArrowCursor);
        setFixedSize(78,34);
        display({});
    }
    void display(AudioLoad::Reading next){
        if(!value.isEmpty() && sample.active==next.active && sample.average==next.average
                && sample.peak==next.peak && sample.late==next.late)return;
        sample=next;
        value=!next.active?QStringLiteral("—"):next.average<1.?QStringLiteral("<1%"):
            next.average>999.?QStringLiteral(">999%"):QString::number(std::lround(next.average))+"%";
        auto hint=next.active?
            QString("Average %1%  ·  Peak %2%\nOver-budget buffers: %3 since audio started.\n"
                    "A missed budget can interrupt audio; it is not a confirmed dropout.")
                .arg(next.average,0,'f',2).arg(next.peak,0,'f',2).arg(next.late):
            QString("Audio idle. Start playback or preview a sound.");
        hint+="\nProcessing time / playback time per buffer, not system CPU.";
        setToolTip(hint);
        setAccessibleDescription(hint);
        update();
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(seam);p.setBrush(bed);
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),4,4);
        const auto color=sample.average>=100.?red:sample.average>=80.?amber:sea;
        const int center=height()/2-3;
        text(p,QRect(7,center-9,24,18),"DSP",low,10,true,Qt::AlignVCenter|Qt::AlignLeft);
        text(p,QRect(29,center-9,width()-36,18),value,
             !sample.active?low:sample.average<80.?ink:color,12,true,Qt::AlignVCenter|Qt::AlignRight,true);
        const QRect rail(7,center+10,width()-14,3);
        p.fillRect(rail,grid);
        if(!sample.active)return;
        auto at=[&](double v){return std::clamp(int(std::lround(rail.width()*.01*v)),1,rail.width());};
        p.fillRect(rail.x(),rail.y(),at(sample.average),rail.height(),color);
        int x=rail.x()+at(sample.peak)-1;
        p.fillRect(x,rail.y()-1,1,rail.height()+2,sample.peak>100.?red:ink);
    }
};
}
