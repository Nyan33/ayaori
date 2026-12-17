// SPDX-License-Identifier: GPL-3.0-only
#include "finish_art.hpp"
#include "controls.hpp"
#include <QDoubleSpinBox>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPointer>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ayaori::devices::ui {

QColor rackAccent() {
    const auto colors=QGuiApplication::palette();
    return colors.window().color().lightness()<120 ? colors.highlight().color() : amber;
}
QColor rackBase() {
    const auto colors=QGuiApplication::palette();
    return colors.window().color().lightness()<120 ? colors.base().color() : QColor("#20242a");
}
QFont type(int px, QFont::Weight weight, bool mono) {
    QFont f;
    if (mono) f.setFamilies({"Cascadia Mono","Consolas","DejaVu Sans Mono","monospace"});
    else f.setFamilies({"Segoe UI","Noto Sans","DejaVu Sans","sans-serif"});
    f.setPixelSize(px);
    f.setWeight(weight);
    return f;
}

void label(QPainter& p, QRectF bounds, const QString& value, QColor color, int px,
           int alignment, QFont::Weight weight, bool mono) {
    p.setFont(type(px,weight,mono));
    p.setPen(color);
    p.drawText(bounds,alignment,value);
}

void well(QPainter& p, QRectF bounds) {
    QLinearGradient g(bounds.topLeft(),bounds.bottomLeft());
    g.setColorAt(0, QColor("#15181c"));
    g.setColorAt(1, QColor("#1c2025"));
    p.setBrush(Qt::NoBrush);
    p.setPen(QColor("#474e56"));
    p.drawRoundedRect(bounds.translated(0,1),3,3);
    p.setPen(shadow);
    p.setBrush(g);
    p.drawRoundedRect(bounds,3,3);
    p.setBrush(Qt::NoBrush);
}

void focusOutline(QPainter& p, QWidget* widget) {
    if (!widget->hasFocus() || !widget->window()->testAttribute(Qt::WA_KeyboardFocusChange)) return;
    p.setBrush(Qt::NoBrush);
    const auto palette=QGuiApplication::palette();
    p.setPen(QPen(studioLightFinish(palette) && widget->objectName()=="insertList"
        ? palette.highlight().color():rackAccent(),1,Qt::DashLine));
    p.drawRoundedRect(widget->rect().adjusted(2,2,-3,-3),2,2);
}
double db(double amplitude) { return 20*std::log10(std::max(.000001,amplitude)); }
QString signedDb(int tenths) {
    return (tenths > 0 ? "+" : "") + QString::number(tenths*.1,'f',1) + " dB";
}
QString frequency(int hz) {
    return hz < 1000 ? QString::number(hz)+" Hz" : QString::number(hz*.001,'f',2)+" kHz";
}

Button::Button(QString title, Style kind, QWidget* parent) : QAbstractButton(parent), style(kind) {
    setText(title);
    setAccessibleName(title);
    setToolTip(title);
    setCursor(Qt::ArrowCursor);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    setSizePolicy(style == Tab || style == Key || style == Available ? QSizePolicy::Expanding : QSizePolicy::Fixed,
                  QSizePolicy::Fixed);
    if (style == Power || style == Switch) {
        const QString file = style == Power ? "power" : "sync";
        onArt.load(":/ayaori/devices/" + file + "-on.png");
        offArt.load(":/ayaori/devices/" + file + "-off.png");
        onDownArt.load(":/ayaori/devices/" + file + "-on-down.png");
        offDownArt.load(":/ayaori/devices/" + file + "-off-down.png");
    }
}
void Button::light(bool on, bool current) {
    if (enabledLight == on && selected == current) return;
    enabledLight = on;
    selected = current;
    update();
}
QSize Button::sizeHint() const {
    if (style == Tab) return {68,40};
    if (style == Available) return {220,42};
    if (style == Power) return {46,46};
    if (style == Switch) return {69,42};
    if (style == Key) return {44,36};
    return {38,38};
}
void Button::paintEvent(QPaintEvent*) {
    const auto colors=QGuiApplication::palette();
    const bool light=(style==Tab || style==Available) && studioLightFinish(colors);
    const auto accent=light?colors.highlight().color():rackAccent();
    const auto legend=light?colors.color(QPalette::PlaceholderText):muted;
    const auto edge=light?colors.mid().color():shadow;
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    if (!isEnabled() && style!=Tab) p.setOpacity(.4);
    if (style == Power || style == Switch) {
        // The socket stays fixed while the rendered membrane or latch travels.
        const auto& original=isDown() ? (enabledLight ? onDownArt : offDownArt)
                                      : (enabledLight ? onArt : offArt);
        p.drawPixmap(rect(),switchArt(style==Power,enabledLight,isDown(),original));
    } else if (style == Available) {
        const auto color=isDown() || underMouse() || hasFocus() ? accent : legend;
        p.fillRect(rect(),light ? (isDown()?colors.button().color().darker(108):
                    underMouse()?colors.button().color():colors.base().color())
                    : (isDown()?recess:underMouse()?steel:rackBase()));
        p.fillRect(0,height()-1,width(),1,edge);
        label(p,QRect(20,0,24,height()),text(),color,12,Qt::AlignCenter,QFont::Medium,true);
        const QPoint centre(63,height()/2);
        p.setPen(QPen(color,1.8,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(centre-QPoint(6,0),centre+QPoint(6,0));
        p.drawLine(centre-QPoint(0,6),centre+QPoint(0,6));
        const bool numbered=property("fxRow").isValid();
        label(p,QRect(88,0,width()-120,height()),numbered?"Empty slot":"Add effect…",color,13,
              Qt::AlignVCenter|Qt::AlignLeft,QFont::Medium);
        if(numbered){
            const int x=width()-18,y=height()/2;
            p.drawLine(x-4,y-2,x,y+2);p.drawLine(x,y+2,x+4,y-2);
        }
    } else if (style == Tab) {
        p.fillRect(rect(),light ? (selected?colors.button().color():underMouse()
                    ?colors.base().color().darker(104):colors.base().color())
                    : (selected?panel:underMouse()?steel:recess));
        if (selected) p.fillRect(0,height()-2,width(),2,accent);
        const int px = width() < 83 ? 12 : 13;
        const int extra = type(px).pixelSize();
        const int tw = QFontMetrics(type(px,QFont::DemiBold)).horizontalAdvance(text());
        const int dot = isEnabled() && width() >= tw + extra + 8 ? extra : 0;
        if (dot) {
            p.setPen(Qt::NoPen);
            p.setBrush(enabledLight ? accent : (light?edge:line));
            p.drawEllipse(QPointF(width()*.5-tw*.5-5,height()*.5),2.6,2.6);
        }
        label(p,QRectF(rect()).translated(dot*.5,0),text(),selected ? accent : legend,px,Qt::AlignCenter,
              selected ? QFont::DemiBold : QFont::Medium);
    } else if (style==Key && objectName()=="addFx" && studioLightFinish(colors)) {
        const auto pressed=isDown();
        const auto name=pressed?"key-down.png":"key-up.png";
        const auto plate=finishArt(name,QPixmap(":/ayaori/devices/"+QString(name)));
        const auto bounds=rect().adjusted(0,0,-1,-1);
        // Keep the bevel fixed as this key stretches to fit the rack header.
        const int edge=plate.width()/4;
        const int side=plate.height()?std::min(bounds.width()/2,qRound(double(edge)*bounds.height()/plate.height())):0;
        auto slice=[&](int at,int width,int source,int span){
            p.drawPixmap(QRect(bounds.left()+at,bounds.top(),width,bounds.height()),plate,
                         QRect(source,0,span,plate.height()));
        };
        slice(0,side,0,edge);
        slice(side,bounds.width()-2*side,edge,plate.width()-2*edge);
        slice(bounds.width()-side,side,plate.width()-edge,edge);
        label(p,bounds.translated(0,pressed?1:0),text(),
              underMouse()?colors.highlight().color().darker(125):colors.windowText().color(),
              13,Qt::AlignCenter,QFont::DemiBold);
    } else {
        const QRectF box = QRectF(rect()).adjusted(1.5,1.5,-1.5,-1.5);
        if (style == Key || underMouse() || isDown()) {
            QLinearGradient g(box.topLeft(),box.bottomLeft());
            g.setColorAt(0,isDown() || selected ? shadow : underMouse() ? QColor("#47505a") : QColor("#383e46"));
            g.setColorAt(1,selected ? QColor("#34312a") : QColor("#22262b"));
            p.setBrush(g);
            p.setPen(shadow);
            p.drawRoundedRect(box,3,3);
            p.setBrush(Qt::NoBrush);
            p.setPen(selected ? accent : QColor("#4e555e"));
            p.drawLine(box.topLeft()+QPointF(3,1),box.topRight()+QPointF(-3,1));
        }
        const QColor c = selected ? accent : enabledLight ? teal : ui::text;
        if (style == Key) label(p,box,text(),c,13,Qt::AlignCenter,QFont::Medium);
        else {
            p.translate(width()*.5,height()*.5+(isDown()?1:0));
            p.setPen(QPen(c,1.6,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if (style == Reset) {
                p.drawArc(QRectF(-7,-7,14,14),185*16,298*16);
                p.drawPolyline(QPolygonF{{-7.,-6.},{-3.,-6.},{-3.,-10.}});
            } else if (style == Open) {
                p.drawPolyline(QPolygonF{{-9.,6.},{-9.,-7.},{-3.,-7.},{-1.,-5.},{8.,-5.},{8.,-2.}});
                p.drawPolygon(QPolygonF{{-9.,6.},{-6.,-2.},{10.,-2.},{7.,6.}});
            } else if (style == Stop) {
                p.fillRect(QRectF(-6.,-6.,12.,12.),c);
            } else if (style == Audition) {
                p.setBrush(c);
                p.drawPolygon(QPolygonF{{-4.,-7.},{6.,0.},{-4.,7.}});
            } else {
                if (style == ArrowLeft) p.scale(-1,1);
                p.drawPolyline(QPolygonF{{-3.,-6.},{3.,0.},{-3.,6.}});
            }
            p.resetTransform();
        }
    }
    focusOutline(p,this);
}

Dial::Dial(int& v, DialSpec d, Edits change, QWidget* parent)
    : QWidget(parent), value(v), spec(std::move(d)), edit(std::move(change)),
      art(":/ayaori/devices/dial.png") {
    setAccessibleName(spec.name);
    setToolTip(spec.name + "  ·  Drag or scroll   Ctrl: fine   Alt: reset   Right click: type");
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::SizeVerCursor);
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    setAttribute(Qt::WA_Hover);
}

double Dial::normalized(int v) const {
    if (spec.log) return std::log(double(v)/spec.low) / std::log(double(spec.high)/spec.low);
    return double(v-spec.low)/(spec.high-spec.low);
}
int Dial::raw(double k) const {
    k = std::clamp(k,0.,1.);
    return int(std::lround(spec.log ? spec.low*std::pow(double(spec.high)/spec.low,k)
                                   : std::lerp(double(spec.low),double(spec.high),k)));
}

void Dial::paintEvent(QPaintEvent*) {
    const auto accent=rackAccent();
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    if (!isEnabled()) p.setOpacity(.37);
    const double t = std::clamp(normalized(value),0.,1.);
    const int frame = std::clamp(int(std::lround(t*60)),0,60);
    const int d = std::clamp(std::min(width()-15,height()-50),45,108);
    const QPointF center(.5*width(),.5*(height()-4));
    const auto ringPoint = [&](double k,double r) {
        const double a = (k*1.5-.75)*std::numbers::pi;
        return QPointF(center.x()+std::sin(a)*r,center.y()-std::cos(a)*r);
    };
    const int ticks = d > 72 ? 24 : 12;
    for (int i=0; i<=ticks; ++i) {
        const double k = double(i)/ticks;
        p.setPen(QPen(k <= t && isEnabled() ? accent : QColor("#77818c"),
                      i%(ticks/6)==0 ? 1.65 : 1.0,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(ringPoint(k,d*.478),ringPoint(k,d*.478 + (i%(ticks/6)==0 ? 4.5 : 2)));
    }
    const QRectF target(center.x()-d*.5,center.y()-d*.5,d,d);
    p.drawPixmap(target,finishArt("dial.png",art),QRectF((frame%8)*128,(frame/8)*128,128,128));
    const bool hot = dragging || underMouse();
    label(p,{0,center.y()-.5*d-23,double(width()),19},spec.name,hot ? text : muted,
          width() < 99 ? 12 : 13,Qt::AlignCenter,QFont::Medium);
    const int decimals = spec.scale >= 100 ? 2 : spec.scale >= 10 ? 1 : 0;
    const auto valueText = spec.format ? spec.format(value) :
           QString::number(value/spec.scale,'f',decimals) + spec.unit;
    const double w = std::min<double>(width()-6,std::max(64,d+4));
    QRectF box(center.x()-.5*w,center.y()+.5*d+1,w,21);
    well(p,box);
    label(p,box,valueText,hot ? accent : text,width() < 103 ? 11 : 12,Qt::AlignCenter,QFont::Medium,true);
    focusOutline(p,this);
}

void Dial::set(int v) {
    v = std::clamp(v,spec.low,spec.high);
    if (value == v) return;
    value = v;
    edit.paint();
}
void Dial::single(int v) {
    edit.begin(); set(v); edit.commit();
}
void Dial::exact() {
    if (dragging || findChild<QDoubleSpinBox*>()) return;
    auto* box = new QDoubleSpinBox(this);
    box->setObjectName("typeValue");
    box->setButtonSymbols(QAbstractSpinBox::NoButtons);
    box->setDecimals(spec.scale >= 100 ? 2 : spec.scale >= 10 ? 1 : 0);
    box->setRange(spec.low/spec.scale,spec.high/spec.scale);
    box->setSingleStep(spec.step/spec.scale);
    box->setValue(value/spec.scale);
    box->setAlignment(Qt::AlignCenter);
    box->setGeometry(3,(height()-32)/2,width()-6,32);
    connect(box,&QDoubleSpinBox::editingFinished,this,[this,box] {
        box->disconnect(this);
        single(int(std::lround(box->value()*spec.scale)));
        box->deleteLater();
        setFocus();
    });
    box->show();
    box->setFocus();
    box->selectAll();
}
void Dial::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton) {
        if(parameterMenu && !e->modifiers().testFlag(Qt::ShiftModifier)){
            auto menu=parameterMenu;
            menu(e->globalPosition().toPoint(),[self=QPointer<Dial>(this)]{if(self)self->exact();});
        }else exact();
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    if (e->modifiers() & Qt::AltModifier) { single(spec.normal); return; }
    origin = e->position();
    atStart = normalized(value);
    dragging = true;
    edit.begin();
}
void Dial::mouseMoveEvent(QMouseEvent* e) {
    if (!dragging) return;
    const double delta = origin.y()-e->position().y();
    set(raw(atStart+delta/((e->modifiers() & Qt::ControlModifier) ? 1600. : 170.)));
}
void Dial::mouseReleaseEvent(QMouseEvent* e) {
    if (!dragging || e->button() != Qt::LeftButton) return;
    dragging = false; edit.commit();
}
void Dial::focusOutEvent(QFocusEvent* e) {
    if (dragging) { dragging = false; edit.commit(); }
    QWidget::focusOutEvent(e);
}
void Dial::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) single(spec.normal);
}
void Dial::wheelEvent(QWheelEvent* e) {
    int delta = e->angleDelta().y();
    if (!delta) return;
    const int step = (e->modifiers() & Qt::ControlModifier) ? 1 : spec.step;
    single(value+(delta > 0 ? step : -step));
    e->accept();
}
bool Dial::cancelGesture() {
    if (!dragging) return false;
    dragging=false;
    edit.cancel();
    return true;
}
bool Dial::event(QEvent* e) {
    // Home resets a focused knob rather than rewinding Studio's transport.
    if (e->type()==QEvent::ShortcutOverride && hasFocus()) {
        auto* key=static_cast<QKeyEvent*>(e);
        if (key->key()==Qt::Key_Home && key->modifiers()==Qt::NoModifier) {
            key->accept(); return true;
        }
    }
    return QWidget::event(e);
}
void Dial::keyPressEvent(QKeyEvent* e) {
    const int step = (e->modifiers() & Qt::ControlModifier) ? 1 : spec.step;
    switch (e->key()) {
    case Qt::Key_Up: case Qt::Key_Right: single(value+step); break;
    case Qt::Key_Down: case Qt::Key_Left: single(value-step); break;
    case Qt::Key_Home: single(spec.normal); break;
    case Qt::Key_Enter: case Qt::Key_Return: exact(); break;
    case Qt::Key_Escape: cancelGesture(); break;
    default: QWidget::keyPressEvent(e);
    }
}

MiniMeter::MiniMeter(QWidget* parent) : QWidget(parent) {
    setAccessibleName("Stereo output peak");
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    setMinimumSize(56,28);
    setMaximumSize(240,28);
}
void MiniMeter::paintEvent(QPaintEvent*) {
    QPainter p(this);
    well(p,QRectF(rect()).adjusted(0,4,-1,-5));
    const int count = (width()-8)/5;
    for (int channel=0; channel<2; ++channel) {
        const double level = db(channel == 0 ? levels.left : levels.right);
        for (int i=0; i<count; ++i) {
            const double tick = -48. + 48.*(i+1)/count;
            const QColor light = tick >= 0 ? QColor("#ff796b") : tick >= -6 ? amber : teal;
            p.fillRect(4+i*5,8+channel*7,4,5,level < tick ? QColor("#3a414a") : light);
        }
    }
}
} // namespace ayaori::devices::ui
