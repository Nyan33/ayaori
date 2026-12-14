// SPDX-License-Identifier: GPL-3.0-only
#include "graphs.hpp"
#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainterPath>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ayaori::devices::ui {
namespace {
constexpr int leftAlign = Qt::AlignVCenter|Qt::AlignLeft;
constexpr int rightAlign = Qt::AlignVCenter|Qt::AlignRight;
const QColor gridLine("#313840");
double logX(double hz) { return std::log(hz/20.)/std::log(1000.); }
void drawCurve(QPainter& p, const QPainterPath& curve, const QRectF& rect, double baseline,
               QColor color) {
    auto filled = curve;
    filled.lineTo(rect.right(),baseline);
    filled.lineTo(rect.left(),baseline);
    filled.closeSubpath();
    QLinearGradient g(rect.topLeft(),rect.bottomLeft());
    auto top = color, bottom = color;
    top.setAlpha(63);
    bottom.setAlpha(7);
    g.setColorAt(0,top);
    g.setColorAt(1,bottom);
    p.save();
    p.setClipRect(rect.adjusted(0,-1,0,1));
    p.fillPath(filled,g);
    p.strokePath(curve,QPen(color,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
    p.restore();
}
void hGrid(QPainter& p, const QRectF& r, int low, int high, int step) {
    for (int n=low; n<=high; n+=step) {
        const double y = r.bottom()-r.height()*(n-low)/(high-low);
        p.setPen(n == 0 ? QColor("#56606c") : gridLine);
        p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
        label(p,{1,y-9,r.left()-8,18},(n>0?"+":"")+QString::number(n),muted,11,rightAlign,QFont::Normal,true);
    }
}
}
QString division(int ticks) {
    for (int n : {1,2,4,8,16,32}) {
        const int base = 3840/n;
        const QString value = "1/" + QString::number(n);
        if (ticks == base) return value;
        if (ticks == base*3/2) return value + " dotted";
        if (ticks == base*2/3) return value + " triplet";
    }
    return QString::number(ticks)+" ticks";
}
Plot::Plot(Page index, Song& s, View& v, Edits edits, QWidget* parent)
    : QWidget(parent), page(index), song(s), view(v), edit(std::move(edits)) {
    setObjectName("responsePlot");
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    if (page == Page::Eq) {
        setAccessibleName("EQ response and band handles");
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setToolTip("Drag a band  ·  Wheel: Q  ·  Ctrl: fine  ·  Right click: filter  ·  Alt: reset");
    }
}
QRectF Plot::grid() const {
    return QRectF(rect()).adjusted(37,16,-24,-27);
}
QPointF Plot::node(int index) const {
    const auto& band = song.rack.bus[view.bus].get<Equalizer>(view.slotId).bands[index];
    const auto r = grid();
    return {r.x()+r.width()*logX(band.hz),
            r.center().y() - (band.hasGain() ? band.gainDb10*r.height()/360. : 0.)};
}
int Plot::nearest(QPointF point) const {
    int hit = -1;
    double best = 22;
    for (int i=0; i<7; ++i) {
        const auto d = QLineF(point,node(i)).length();
        if (d < best) { hit = i; best = d; }
    }
    return hit;
}

void Plot::eq(QPainter& p) {
    const auto r = grid();
    auto config = song.rack.bus[view.bus].get<Equalizer>(view.slotId);
    const bool active = config.enabled;
    config.enabled = true;
    Eq processor;
    processor.prepare(config, view.rate);
    hGrid(p,r,-18,18,r.height() < 136 ? 18 : 6);
    for (int hz : {20,30,40,50,60,70,80,90,100,200,300,400,500,600,700,800,900,
                   1000,2000,3000,4000,5000,6000,7000,8000,9000,10000,20000}) {
        const double x = r.x()+r.width()*logX(hz);
        const bool major = hz == 20 || hz == 100 || hz == 1000 || hz == 10000 || hz == 20000;
        p.setPen(major ? gridLine : QColor("#252b31"));
        p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
        const bool extra = hz == 50 || hz == 200 || hz == 500 || hz == 2000 || hz == 5000;
        if (major || (extra && width() > 425)) {
            const QString v = hz < 1000 ? QString::number(hz) : QString::number(hz/1000)+"k";
            label(p,{x-21,r.bottom()+5,42,19},v,muted,11,Qt::AlignCenter,QFont::Normal,true);
        }
    }
    QPainterPath total, individual;
    for (int i=0; i<=int(r.width()); ++i) {
        const double x = r.left()+i, f = 20*std::pow(1000.,i/r.width());
        auto sample = [&](QPainterPath& path, int band) {
            double y = r.center().y()-r.height()*processor.responseDb(f,band)/36;
            if (i) path.lineTo(x,y); else path.moveTo(x,y);
        };
        sample(total,-1);
        sample(individual,view.band);
    }
    p.save();
    p.setClipRect(r);
    p.strokePath(individual,QPen(blue,1.3,Qt::DashLine));
    p.restore();
    drawCurve(p,total,r,r.center().y(),active ? rackAccent() : muted);
    for (int i=0; i<=7; ++i) {
        if (i == view.band) continue;
        const int k = i == 7 ? view.band : i;
        const bool selected = k == view.band;
        const QPointF at = node(k);
        const double size = selected ? 11 : 9.5;
        if (selected) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255,184,90,45));
            p.drawEllipse(at,15,15);
        }
        const bool off = config.bands[k].type == Filter::Off;
        p.setPen(QPen(selected ? rackAccent() : off ? line : muted,1.2));
        p.setBrush(selected ? rackAccent() : recess);
        p.drawEllipse(at,size,size);
        label(p,{at.x()-10,at.y()-10,20,20},QString::number(k+1),selected ? shadow : off ? muted : text,
              12,Qt::AlignCenter,QFont::Bold);
    }
}
void Plot::delay(QPainter& p) {
    const auto& d = song.rack.bus[view.bus].get<Delay>(view.slotId);
    const int bpm = song.value(Tempo,view.tick);
    const double ms = d.sync ? 60000.*d.ticks/(PPQ*bpm) : d.ms;
    const auto r = QRectF(rect()).adjusted(37,41,-22,-26);
    const double center = r.center().y();
    const int n = width() < 440 ? 6 : 8;
    const double step = r.width()/n;
    label(p,{14,6,double(width()-28),24},d.sync ? division(d.ticks)+"  /  "+QString::number(bpm)+" BPM"
                                                : "Free time",muted,13,leftAlign,QFont::Medium);
    label(p,{14,6,double(width()-28),24},QString::number(ms,'f',1)+" ms",rackAccent(),15,
          rightAlign,QFont::DemiBold,true);
    label(p,{6,r.top(),23,r.height()/2},"L",blue,12);
    label(p,{6,center,23,r.height()/2},"R",teal,12);
    p.setPen(QPen(gridLine,1));
    p.drawLine(QPointF(r.left(),center),QPointF(r.right(),center));
    for (int i=0; i<=n; ++i) {
        const double x = r.left()+i*step;
        p.setPen(QPen(gridLine,1,Qt::DashLine));
        p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
        if (i%2 == 0) {
            const double seconds = ms*i*.001;
            label(p,{x-26,r.bottom()+4,52,19},i ? QString::number(seconds,'f',seconds < .1 ? 3:2) : "0 s",
                  muted,11,Qt::AlignCenter,QFont::Normal,true);
        }
        const double gain = i ? .01*d.wet * std::pow(.01*d.feedback,i-1) : .01*d.dry;
        for (int side : {-1,1}) {
            if (d.pingPong && i && ((side < 0) != bool(i%2))) continue;
            const double de = 1.+db(gain)/60.;
            if (de <= 0) continue;
            const double y = center+side*(r.height()*.48)*de;
            const auto ink = !i ? rackAccent() : side < 0 ? blue : teal;
            p.setPen(QPen(ink,3.8,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(QPointF(x,center),QPointF(x,y));
            p.setBrush(ink);
            p.setPen(Qt::NoPen);
            p.drawEllipse(QPointF(x,y),3,3);
        }
    }
}

void Plot::room(QPainter& p) {
    const auto& c = song.rack.bus[view.bus].get<Reverb>(view.slotId);
    const QRectF r = grid();
    hGrid(p,r,-60,0,15);
    const double end = std::ceil((c.preMs+c.decayMs)/250.) * 250.;
    const double x0 = r.left() + r.width()*c.preMs/end;
    const double x1 = x0 + r.width()*c.decayMs/end;
    for (int i=0; i<=4; ++i) {
        double x = r.left()+i*r.width()/4;
        p.setPen(gridLine);
        p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
        label(p,{x-25,r.bottom()+4,50,19},QString::number(i*end/4000.,'f',2)+"s",muted,11);
    }
    QPainterPath curve;
    curve.moveTo(r.left(),r.bottom());
    curve.lineTo(x0,r.bottom());
    curve.lineTo(x0,r.top());
    curve.lineTo(x1,r.bottom());
    drawCurve(p,curve,r,r.bottom(),teal);
    label(p,{r.left(),r.top()+7,r.width()-4,22},"Decay  ·  RT60",text,13,rightAlign);
}

void Plot::waveform(QPainter& p) {
    auto& inst = song.rack.instruments[view.bus];
    if (inst.kinu) {
        KinuSignal signal;signal.prepare(*inst.kinu,view.rate);
        KinuFrame frame(*inst.kinu);
        auto r=QRectF(rect()).adjusted(12,30,-12,-12);
        p.setPen(gridLine);
        for(int i=0;i<=10;++i){
            auto x=r.left()+r.width()*i/10.;
            p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
        }
        for(int i=0;i<=4;++i){
            auto y=r.top()+r.height()*i/4.;
            p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
        }
        for(int ch=1;ch>=0;--ch){
            QPainterPath line;
            for(int i=0;i<=512;++i){
                auto sample=signal.oscillators(i/128.,220.,frame);
                QPointF q(r.left()+r.width()*i/512.,r.center().y()-.4*r.height()*(ch?sample.right:sample.left));
                if(i)line.lineTo(q);else line.moveTo(q);
            }
            p.strokePath(line,QPen(ch?lilac:teal,1.65));
        }
        label(p,{12,5,r.width(),20},"Stereo wave",muted,12,leftAlign);
        label(p,{12,5,r.width(),20},"A3",teal,12,rightAlign);return;
    }
    if (!inst.font) {
        label(p,QRectF(rect()).translated(0,-13),song.tracks[view.bus].sample.data?"WAV sampler":"Track source",text,16,Qt::AlignCenter,QFont::Medium);
        label(p,QRectF(rect()).translated(0,15),"Choose an instrument above",muted,13);
        return;
    }
    auto* patch = inst.font->find(inst.bank,inst.program);
    if (!patch) return;
    auto& zones = patch->zones;
    auto i = std::find_if(zones.begin(),zones.end(),[](auto& z){return z.matches(60,100);});
    const auto& z = i == zones.end() ? zones.front() : *i;
    const auto r = QRectF(rect()).adjusted(16,35,-16,-26);
    const int count = std::min(z.end-z.first, std::max(64,z.rate/64));
    const auto toX = [&](int sample) { return r.left()+r.width()*(sample-z.first)/count; };
    for (int n=0; n<=12; ++n) {
        p.setPen(gridLine);
        const double x = r.left()+n*r.width()/12;
        p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
    }
    for (int n=0; n<=4; ++n) {
        p.setPen(n == 2 ? QColor("#47515b") : gridLine);
        const double y = r.top()+n*r.height()/4;
        p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
    }
    QPainterPath path;
    for (int n=0; n<count; ++n) {
        const auto v = inst.font->sample(z.first+n);
        const double x = toX(z.first+n), y = r.center().y()-v*r.height()*.49;
        if (n) path.lineTo(x,y); else path.moveTo(x,y);
    }
    p.strokePath(path,QPen(lilac,1.8));
    label(p,{r.left(),6,r.width(),22},"Sample",muted,12,leftAlign);
    label(p,{r.left(),6,r.width(),22},QString::number(z.rate/1000.,'g',4)+" kHz",muted,12,rightAlign);
    label(p,{r.left(),r.bottom()+3,r.width(),19},"0",muted,11,leftAlign);
    label(p,{r.left(),r.bottom()+3,r.width(),19},QString::number(count*1000./z.rate,'f',2)+" ms",muted,11,rightAlign);
}

void Plot::dynamics(QPainter& p) {
    auto c = song.rack.bus[view.bus].get<Compressor>(view.slotId);
    const auto& bus = view.meters.bus[view.bus];
    Comp comp;
    comp.prepare(c,view.rate);
    QRectF r = grid().adjusted(0,0,-94,0);
    hGrid(p,r,-60,0,15);
    for (int i=0; i<=4; ++i) {
        const double x = r.left()+r.width()*i/4.;
        p.setPen(gridLine);
        p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
        label(p,{x-18,r.bottom()+4,36,19},QString::number(i*15-60),muted,11);
    }
    p.setPen(QPen(QColor("#56606c"),1,Qt::DashLine));
    p.drawLine(r.bottomLeft(),r.topRight());
    QPainterPath path;
    for (int i=0; i<=int(r.width()); ++i) {
        const double f = -60.+i*60./r.width();
        const double y = r.top()-(f-comp.curveDb(f)+.1*c.makeupDb10)*r.height()/60.;
        if (i) path.lineTo(r.left()+i,y); else path.moveTo(r.left(),y);
    }
    drawCurve(p,path,r,r.bottom(),c.enabled ? rackAccent() : muted);
    const double threshold = r.right()+c.thresholdDb10*r.width()/600.;
    p.setPen(QPen(teal,1.2,Qt::DashLine));
    p.drawLine(QPointF(threshold,r.bottom()),QPointF(threshold,r.top()));
    const auto x = r.right()+31;
    const double height = r.height() - 13;
    for (int i=0; i<24; ++i) {
        const auto color = bus.reductionDb > i ? amber : steel;
        p.fillRect(QRectF(x,r.top()+height*i/24.,22,std::max(1.,height/24.-1.)),color);
    }
    label(p,{x+27,r.top()-7,34,18},"GR",muted,11);
    label(p,{x+27,r.bottom()-23,34,18},"24",muted,11);
    label(p,{x-15,r.bottom(),86,22},QString::number(bus.reductionDb,'f',1)+" dB",rackAccent(),12,
          Qt::AlignCenter,QFont::DemiBold,true);
}

void Plot::meter(QPainter& p) {
    const bool master = page == Page::Limiter;
    const auto& bus = view.meters.bus[view.bus];
    QRectF r = grid().adjusted(0,0,-6,-3);
    const int row = r.height() < 140 ? 14 : 21;
    const double h = row*(master ? 3 : 2);
    const double right = r.right()-42;
    const double span = right-r.left();
    const double top = r.bottom()-h;
    const auto valueX = [&](double val) {
        return r.left()+span*std::clamp((val+60.)/60.,0.,1.);
    };
    for (int n=0; n<(master ? 3:2); ++n) {
        const bool reduction = n == 2;
        const double level = reduction ? bus.limitDb : db(n == 0 ? bus.left : bus.right);
        const double y = top+row*n;
        label(p,{3,y,30,double(row)},n==0 ? "L" : n==1 ? "R" : "GR",muted,11);
        const int steps = int(span/5);
        for (int i=0; i<steps; ++i) {
            double at = (i+1.)/steps;
            const bool active = reduction ? level > 60.*(1-at) : level >= 60.*(at-1.);
            QColor ink = reduction ? amber : at >= 1 ? QColor("#ff796b") : at >= .9 ? amber : teal;
            p.fillRect(QRectF(r.left()+i*span/steps,y+2,span/steps-1,row-4),active ? ink : steel);
        }
        label(p,{right+4,y,57,double(row)},level < -80 ? QString::fromUtf8("−∞") : QString::number(level,'f',1),
              reduction ? amber : text,12,rightAlign,QFont::Medium,true);
    }
    for (int tick : {-60,-48,-36,-24,-12,-6,0}) {
        if (tick == -6 && width() < 440) continue;
        label(p,{valueX(tick)-20,r.bottom()+4,40,18},QString::number(tick),muted,11);
    }
    QRectF history(r.left(),r.top()+21,span,top-r.top()-28);
    if (history.height() < 10) return;
    hGrid(p,history,-60,0,history.height() < 66 ? 60 : 30);
    label(p,{r.left(),r.top()-9,span,21},"Post  ·  dBFS",muted,11,leftAlign);
    const auto x0 = r.left();
    for (int ch=0; ch<2; ++ch) {
        QPainterPath path;
        for (size_t i=0; i<view.trace.size(); ++i) {
            const auto& peak = view.trace[(view.cursor+i)%view.trace.size()];
            const double level = db(ch ? peak.right : peak.left);
            const double x = x0+span*i/(view.trace.size()-1);
            const double y = history.top()+history.height()*std::clamp(-level/60.,0.,1.);
            if (i) path.lineTo(x,y); else path.moveTo(x,y);
        }
        drawCurve(p,path,history,history.bottom(),ch ? teal : blue);
    }
    if (master) {
        const int ceiling = song.rack.bus[view.bus].get<Limiter>(view.slotId).ceilingDb10;
        label(p,{x0,r.top()-9,span,21},"Ceiling  "+signedDb(ceiling),rackAccent(),11,rightAlign);
        const double y = history.top()-ceiling*history.height()/600.;
        p.setPen(QPen(rackAccent(),1,Qt::DashLine));
        p.drawLine(QPointF(x0,y),QPointF(right,y));
    }
}
void Plot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    well(p,QRectF(rect()).adjusted(1,1,-1,-2));
    switch(page) {
    case Page::Empty: break;
    case Page::Eq: eq(p); break;
    case Page::Instrument: waveform(p); break;
    case Page::Delay: delay(p); break;
    case Page::Room: room(p); break;
    case Page::Dynamics: dynamics(p); break;
    case Page::Utility: case Page::Limiter: meter(p); break;
    }
    focusOutline(p,this);
}
void Plot::mousePressEvent(QMouseEvent* e) {
    if (page != Page::Eq || !selectBand) return;
    int k = nearest(e->position());
    if (k < 0) return;
    selectBand(k);
    auto& band = song.rack.bus[view.bus].get<Equalizer>(view.slotId).bands[k];
    if (e->button() == Qt::RightButton) {
        QMenu menu(this);
        for (int i=0; i<int(filterNames.size()); ++i) {
            auto* action = menu.addAction(filterNames[i]);
            action->setCheckable(true);
            action->setChecked(int(band.type)==i);
            action->setData(i);
        }
        if (auto* a = menu.exec(e->globalPosition().toPoint())) {
            edit.begin(); band.type = Filter(a->data().toInt()); edit.commit();
        }
    } else if (e->button() == Qt::LeftButton) {
        edit.begin();
        if (e->modifiers() & Qt::AltModifier) {
            band = Equalizer{}.bands[k];
            edit.commit();
        } else {
            drag = k;
            origin = e->position();
            start = node(k);
            unsetCursor();
        }
    }
}
void Plot::mouseMoveEvent(QMouseEvent* e) {
    if (page != Page::Eq || drag < 0) return;
    if ((e->position()-origin).manhattanLength()>=QApplication::startDragDistance())
        setCursor(Qt::ClosedHandCursor);
    const auto r = grid();
    const QPointF target = start + (e->position()-origin)*((e->modifiers()&Qt::ControlModifier) ? .1 : 1.);
    auto& b = song.rack.bus[view.bus].get<Equalizer>(view.slotId).bands[drag];
    const double k = std::clamp((target.x()-r.x())/r.width(),0.,1.);
    b.hz = int(std::lround(20*std::pow(1000.,k)));
    if (b.hasGain()) b.gainDb10 = int(std::lround(std::clamp((r.center().y()-target.y())*360./r.height(),-180.,180.)));
    edit.paint();
}
void Plot::mouseReleaseEvent(QMouseEvent* e) {
    if (drag < 0 || e->button() != Qt::LeftButton) return;
    drag = -1;
    unsetCursor();
    edit.commit();
}
bool Plot::event(QEvent* e) {
    const auto kind=e->type();
    if (kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate || kind==QEvent::Hide ||
        kind==QEvent::TouchCancel || kind==QEvent::UngrabMouse) cancelGesture();
    return QWidget::event(e);
}
bool Plot::cancelGesture() {
    if (drag < 0) return false;
    drag=-1;
    unsetCursor();
    edit.cancel();
    return true;
}
void Plot::keyPressEvent(QKeyEvent* e) {
    if (e->key()==Qt::Key_Escape && cancelGesture()) return;
    if (page == Page::Eq && selectBand && e->key() >= Qt::Key_1 && e->key() <= Qt::Key_7) {
        selectBand(e->key()-Qt::Key_1); return;
    }
    QWidget::keyPressEvent(e);
}
void Plot::wheelEvent(QWheelEvent* e) {
    if (page != Page::Eq || !selectBand || drag >= 0 || !e->angleDelta().y()) return;
    int k = nearest(e->position());
    if (k < 0) k = view.band;
    selectBand(k);
    auto& b = song.rack.bus[view.bus].get<Equalizer>(view.slotId).bands[k];
    edit.begin();
    const int delta = e->modifiers() & Qt::ControlModifier ? 1 : 5;
    b.q100 = std::clamp(b.q100+(e->angleDelta().y() > 0 ? delta : -delta),10,1200);
    edit.commit();
    e->accept();
}
} // namespace ayaori::devices::ui
