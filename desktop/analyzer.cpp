// SPDX-License-Identifier: GPL-3.0-only
#include "analyzer.hpp"
#include "console.hpp"
#include "src/devices/ui/finish_art.hpp"
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace ui {
namespace {
constexpr double tau=2*std::numbers::pi;
bool lightPanels(){return devices::studioLightFinish(QGuiApplication::palette());}
void well(QPainter& p,QRect area){
    QLinearGradient glass(0,area.top(),0,area.bottom());
    const bool light=lightPanels();
    glass.setColorAt(0,light?slab.darker(105):QColor("#13161a"));
    glass.setColorAt(1,light?bed:QColor("#181b20"));
    p.fillRect(area,glass);p.setPen(light?grid:seam);p.drawRect(area);
    line(p,area.left(),area.bottom()+1,area.right(),area.bottom()+1,light?slab:QColor("#444950"));
}
}
Analyzer::Analyzer(){setMinimumSize(294,268);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);}
void Analyzer::select(int track){
    if(bus!=track){bus=track;hold=false;reset();}
}
void Analyzer::reset(){
    index=frames=0;l.fill(0);r.fill(0);energy.fill(0);dirty=false;
    rms[0]=rms[1]=peak[0]=peak[1]=0;update();
}
void Analyzer::feed(const Monitor::Packet& packet){
    if(hold || packet.bus!=bus)return;
    for(int j=0;j<packet.frames;++j){
        l[index]=packet.samples[j*2];r[index]=packet.samples[j*2+1];
        index=(index+1)&(N-1);
    }
    frames=std::min(N,frames+packet.frames);dirty=true;
}
void Analyzer::refresh(){if(dirty){calculate();dirty=false;update();}}
// One UI-thread complex FFT packs the L and R streams. Combining the energy
// of mirrored bins recovers both channels, including phase-inverted material.
// No UI, FFT or allocation runs in the device callback.
void Analyzer::calculate(){
    using C=std::complex<double>;
    std::array<C,N> z;
    double sum[2]={};peak[0]=peak[1]=0;
    for(int i=0;i<N;++i){
        int frame=(index+i)&(N-1);
        auto a=l[frame],b=r[frame];
        double w=.5-.5*std::cos(tau*i/N);
        z[i]=C(a*w,b*w);
        sum[0]+=a*a;sum[1]+=b*b;
        peak[0]=std::max(peak[0],std::abs(a));peak[1]=std::max(peak[1],std::abs(b));
    }
    for(int c=0;c<2;++c)rms[c]=float(std::sqrt(sum[c]/std::max(1,frames)));
    for(unsigned i=1,j=0;i<N;++i){
        unsigned bit=N>>1;
        for(;j&bit;bit>>=1)j^=bit;
        j^=bit;if(i<j)std::swap(z[i],z[j]);
    }
    for(int span=2;span<=N;span*=2){
        C step=std::polar(1.,-tau/span);
        for(int i=0;i<N;i+=span){
            C rot(1,0);
            for(int j=0;j<span/2;++j){
                auto a=z[i+j],b=z[i+j+span/2]*rot;
                z[i+j]=a+b;z[i+j+span/2]=a-b;rot*=step;
            }
        }
    }
    for(int i=1;i<N/2;++i)energy[i]=4.*(std::norm(z[i])+std::norm(z[N-i]))/(N*N);
}
void Analyzer::spectrum(QPainter& p,QRect area){
    well(p,area);
    auto plot=area.adjusted(35,10,-16,-23);
    auto x=[&](double hz){return plot.left()+std::log(hz/20.)/std::log(1000.)*plot.width();};
    auto y=[&](double db){return plot.top()+std::clamp(-db/90.,0.,1.)*plot.height();};
    const bool light=lightPanels();
    const auto scale=light?dim:low;
    int left=0;
    for(int hz:{20,50,100,200,500,1000,2000,5000,10000,20000}){
        int at=int(x(hz));
        line(p,at,plot.top(),at,plot.bottom(),light?grid:QColor("#2b3038"));
        if(at-left<30)continue;
        QString s=hz<1000?QString::number(hz):QString::number(hz/1000)+"k";
        text(p,QRect(at-20,plot.bottom()+2,40,18),s,scale,10,false,Qt::AlignCenter,true);left=at;
    }
    for(int db=0;db>=-90;db-=plot.height()<158?30:15){
        int row=int(y(db));
        line(p,plot.left(),row,plot.right(),row,light?grid:QColor("#2f353e"));
        text(p,QRect(area.left()+2,row-8,27,16),QString::number(db),scale,10,false,Qt::AlignRight|Qt::AlignVCenter,true);
    }
    if(!frames)return;
    p.save();p.setClipRect(plot);p.setRenderHint(QPainter::Antialiasing);
    QPainterPath envelope;
    auto c=bus>devices::Master?sea:bus==devices::Master?amber:trackColor[bus];
    if(light && bus!=devices::Master)c=c.darker(228);
    for(int i=1;i<N/2;++i){
        auto hz=i*(Rate/double(N));
        auto pt=QPointF(x(hz),y(10*std::log10(std::max(energy[i],1e-10))));
        if(i==1)envelope.moveTo(pt);else envelope.lineTo(pt);
        if(hz>20000)break;
    }
    p.setBrush(Qt::NoBrush);p.setPen(QPen(c,1.35));p.drawPath(envelope);
    envelope.lineTo(plot.right()+4,plot.bottom()+4);
    envelope.lineTo(plot.left()-80,plot.bottom()+4);envelope.closeSubpath();
    QLinearGradient fill(0,plot.top(),0,plot.bottom());
    c.setAlpha(96);fill.setColorAt(0,c);c.setAlpha(6);fill.setColorAt(1,c);
    p.fillPath(envelope,fill);p.restore();
}
void Analyzer::scope(QPainter& p,QRect area){
    well(p,area);
    auto plot=area.adjusted(24,7,-9,-8);
    const bool light=lightPanels();
    for(int i=0;i<=8;++i){
        int x=plot.left()+plot.width()*i/8;
        line(p,x,plot.top(),x,plot.bottom(),light?grid:QColor("#282e36"));
    }
    for(int channel=0;channel<2;++channel){
        auto& source=channel?r:l;
        int middle=plot.top()+(2*channel+1)*plot.height()/4;
        text(p,QRect(area.x(),middle-8,24,16),channel?"R":"L",dim,10,true,Qt::AlignCenter);
        line(p,plot.left(),middle,plot.right(),middle,light?grid.darker(119):QColor("#3a404a"));
        if(!frames)continue;
        const auto signal=channel?sea:blue;
        p.setPen(light?signal.darker(228):signal);
        for(int x=0;x<plot.width();++x){
            int a=x*scopeFrames/plot.width(),b=std::max(a+1,(x+1)*scopeFrames/plot.width());
            float lo=1.f,hi=-1.f;
            for(int j=a;j<b;++j){
                float v=std::clamp(source[(index+N-scopeFrames+j)&(N-1)],-1.f,1.f);
                lo=std::min(lo,v);hi=std::max(hi,v);
            }
            p.drawLine(plot.left()+x,middle-int(hi*plot.height()*.24),
                       plot.left()+x,middle-int(lo*plot.height()*.24));
        }
    }
}
void Analyzer::paintEvent(QPaintEvent*){
    QPainter p(this);int h=height(),w=width();
    int split=h*55/100;
    text(p,QRect(0,0,w,22),"Spectrum",ink,13,true);
    text(p,QRect(0,0,w,22),"dBFS     ·     Hz",low,11,false,Qt::AlignRight|Qt::AlignVCenter);
    spectrum(p,QRect(0,27,w-2,split-32));
    text(p,QRect(0,split+3,w,23),"Stereo waveform",ink,13,true);
    text(p,QRect(0,split+3,w,23),QString("%1 ms").arg(scopeFrames*1000./Rate,0,'f',1),
         dim,11,false,Qt::AlignRight|Qt::AlignVCenter,true);
    scope(p,QRect(0,split+30,w-2,h-split-72));
    int size=w<440?10:12;
    for(int c=0;c<2;++c){
        auto s=QString("%1    %2   /   %3").arg(c?"R":"L",levelText(peak[c]),levelText(rms[c]));
        const auto color=c?sea:blue;
        text(p,QRect(c*w/2,h-37,w/2,20),s,lightPanels()?color.darker(228):color,
             size,true,Qt::AlignCenter,true);
    }
    text(p,QRect(0,h-18,w,18),"Peak   /   RMS      ·      dBFS",low,10,false,Qt::AlignCenter);
}
}
