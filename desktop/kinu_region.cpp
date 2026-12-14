// SPDX-License-Identifier: GPL-3.0-only
#include "kinu_region.hpp"
#include "src/devices/ui/controls.hpp"
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace ui {
using ayaori::devices::KinuSource;

QString keyLabel(int midi){
    static constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return QString::fromLatin1(names[midi%12])+QString::number(midi/12-1);
}
int wavKey(const QString& path){
    static const QRegularExpression tail("(?:^|[ _.-])([A-Ga-g])([#b]?)(-?[0-9])$");
    auto hit=tail.match(QFileInfo(path).completeBaseName());
    if(hit.hasMatch()){
        constexpr int keys[]={0,2,4,5,7,9,11};
        const auto i=QString("CDEFGAB").indexOf(hit.captured(1).toUpper());
        const int adjust=hit.captured(2)=="#"?1:hit.captured(2)=="b"?-1:0;
        const int n=(hit.captured(3).toInt()+1)*12+keys[i]+adjust;
        if(n>=0&&n<=127)return n;
    }
    return 60;
}
void KinuSourcePanel::dragEnterEvent(QDragEnterEvent* e){
    over=accept&&accept(*e->mimeData(),false);
    if(over)e->acceptProposedAction();
    update();
}
void KinuSourcePanel::dragLeaveEvent(QDragLeaveEvent* e){over=false;update();e->accept();}
void KinuSourcePanel::dropEvent(QDropEvent* e){
    if(accept&&accept(*e->mimeData(),true)){
        e->setDropAction(Qt::CopyAction);e->accept();
    }
    over=false;update();
}
void KinuSourcePanel::paintEvent(QPaintEvent*){
    QPainter p(this);p.fillRect(rect(),QColor("#282d33"));
    p.setPen(over?amber:grid);p.drawLine(1,0,width()-2,0);
    if(over){p.setPen(QPen(amber,2.));p.drawRect(rect().adjusted(1,1,-1,-1));}
}
KinuRegion::KinuRegion(Source& s,QColor c):current(s),hue(c){
    setFocusPolicy(Qt::StrongFocus);setMouseTracking(true);setMinimumHeight(72);
    setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
    setToolTip("Drag the upper handles to trim. Lower handles set the loop. Esc cancels a drag.");
}
QRect KinuRegion::plot() const {return rect().adjusted(12,17,-12,-17);}
int KinuRegion::marker(int i) const {
    const auto& s=current;
    const int frames[]={s.first,s.last,s.loopIn,s.loopOut};
    return plot().left()+qRound(double(frames[i])*plot().width()/s.audio->frames());
}
int KinuRegion::markerAt(QPoint pos) const {
    if(!current.audio)return -1;
    int offset=pos.y()>=plot().center().y()&&current.loop?2:0;
    int left=std::abs(pos.x()-marker(offset)),right=std::abs(pos.x()-marker(offset+1));
    if(std::min(left,right)>15)return -1;
    if(left==right)return offset+int(pos.x()>marker(offset));
    return offset+int(right<left);
}
void KinuRegion::moveTo(int pixel){
    auto& s=current;
    auto r=plot();
    if(drag<0||!s.audio||r.width()<=0)return;
    const int frame=qRound(double(std::clamp(pixel-r.left(),0,r.width()))*s.audio->frames()/r.width());
    switch(drag){
    case 0:
        s.first=std::min(frame,s.last-1);
        s.loopIn=std::max(s.first,s.loopIn);
        s.loopOut=std::max(s.loopOut,s.loopIn+1);break;
    case 1:
        s.last=std::max(frame,s.first+1);
        s.loopOut=std::min(s.last,s.loopOut);
        s.loopIn=std::min(s.loopIn,s.loopOut-1);break;
    case 2:s.loopIn=std::clamp(frame,s.first,s.loopOut-1);break;
    case 3:s.loopOut=std::clamp(frame,s.loopIn+1,s.last);break;
    }
    if(!s.loop&&!before.loop&&before.loopIn==before.first&&before.loopOut==before.last){s.loopIn=s.first;s.loopOut=s.last;}
    updateDraft();update();
}
void KinuRegion::mousePressEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton)return;
    drag=markerAt(e->pos());
    if(drag>=0){setCursor(Qt::SizeHorCursor);before=current;begin();e->accept();}
}
void KinuRegion::mouseMoveEvent(QMouseEvent* e){
    if(drag>=0){moveTo(e->pos().x());return;}
    setCursor(markerAt(e->pos())<0?Qt::ArrowCursor:Qt::SizeHorCursor);
}
void KinuRegion::mouseReleaseEvent(QMouseEvent* e){
    if(drag<0||e->button()!=Qt::LeftButton)return;
    moveTo(e->pos().x());drag=-1;before={};
    if(!rect().contains(e->pos()) || markerAt(e->pos())<0)unsetCursor();
    finish(true);
}
bool KinuRegion::cancelDrag(){
    if(drag<0)return false;
    drag=-1;unsetCursor();current=before;before={};finish(false);return true;
}
void KinuRegion::keyPressEvent(QKeyEvent* e){
    if(e->key()==Qt::Key_Escape&&cancelDrag()){e->accept();return;}
    QWidget::keyPressEvent(e);
}
bool KinuRegion::event(QEvent* e){
    const auto kind=e->type();
    if(kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate || kind==QEvent::Hide ||
       kind==QEvent::TouchCancel || kind==QEvent::UngrabMouse){
        cancelDrag();unsetCursor();
    }else if(drag<0){
        if(kind==QEvent::Leave)unsetCursor();
        if(kind==QEvent::Enter)
            setCursor(markerAt(static_cast<QEnterEvent*>(e)->position().toPoint())<0
                      ?Qt::ArrowCursor:Qt::SizeHorCursor);
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
        if(kind==QEvent::DevicePixelRatioChange){
            if(underMouse() && markerAt(mapFromGlobal(QCursor::pos()))>=0)setCursor(Qt::SizeHorCursor);
            else unsetCursor();
        }
#endif
    }
    return QWidget::event(e);
}
void KinuRegion::updatePeaks(){
    int n=plot().width();
    if(!current.audio||n<=0)return;
    if(visible==current.audio&&peaks.size()==n)return;
    visible=current.audio;peaks.resize(n);
    const auto frames=visible->frames(),ch=visible->channels;
    double peak=.002;
    for(int i=0;i<n;++i){
        double lo=0.,hi=0.;
        auto b=int(qint64(i)*frames/n)*ch;
        int end=std::max(b+ch,int(qint64(i+1)*frames/n)*ch);
        for(;b<end;++b){
            double x=visible->pcm[b]/32768.;lo=std::min(lo,x);hi=std::max(hi,x);
        }
        peaks[i]={lo,hi};peak=std::max(peak,std::max(-lo,hi));
    }
    // Normalize only the drawing, not playback or the stored samples.
    for(auto& bin:peaks){bin.first/=peak;bin.second/=peak;}
}
void KinuRegion::paintEvent(QPaintEvent*){
    QPainter p(this);const auto r=plot();
    ayaori::devices::ui::well(p,r.adjusted(-5,-1,5,1));
    if(!current.audio||r.width()<=0)return;
    const auto& s=current;
    updatePeaks();p.setPen(grid);
    p.drawLine(r.left(),r.center().y(),r.right(),r.center().y());
    if(s.loop){
        auto tint=amber;tint.setAlpha(23);
        p.fillRect(marker(2),r.top(),marker(3)-marker(2),r.height(),tint);
    }
    const auto first=marker(0),last=marker(1);
    const auto center=r.center().y();const auto scale=.47*r.height();
    for(int i=0;i<peaks.size();++i){
        auto x=r.left()+i;
        p.setPen(x<first||x>=last?grid:hue);
        p.drawLine(x,center-qRound(scale*peaks[i].second),x,center-qRound(scale*peaks[i].first));
    }
    for(int i=0;i<(s.loop?4:2);++i){
        const int x=marker(i);QColor pen=i<2?ink:amber;
        p.setPen(QPen(pen,i==drag?2.:1.));p.drawLine(x,r.top(),x,r.bottom());
        p.setPen(Qt::NoPen);p.setBrush(pen);
        const int y=i<2?r.top():r.bottom();
        const int dx=i%2?-9:9,dy=i<2?10:-10;
        p.drawPolygon(QPolygon({QPoint(x,y),QPoint(x,y+dy),QPoint(x+dx,y+dy)}));
    }
    QString detail=QString("%1 – %2 s   ·   %3 kHz  %4")
        .arg(double(s.first)/s.audio->rate,0,'f',3).arg(double(s.last)/s.audio->rate,0,'f',3)
        .arg(s.audio->rate/1000.,0,'g',4).arg(s.audio->channels==1?"mono":"stereo");
    text(p,QRect(22,0,width()-44,15),detail,dim,11,false,Qt::AlignCenter,true);
    if(s.loop){
        int frames=std::min((s.loopOut-s.loopIn)/2,(s.fadeMs*s.audio->rate+500)/1000);
        auto line=QString("Loop %1 – %2   ·   %3 ms fade").arg(s.loopIn).arg(s.loopOut)
            .arg(1000.*frames/s.audio->rate,0,'f',1);
        text(p,QRect(22,height()-15,width()-44,15),line,amber,11,false,Qt::AlignCenter,true);
    }
}
} // namespace ui
