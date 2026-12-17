// SPDX-License-Identifier: GPL-3.0-only
#include "finish_art.hpp"
#include "insert_list.hpp"
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QSpinBox>
#include <QShortcut>
#include <QWheelEvent>
#include <cmath>

namespace ayaori::devices::ui {
InsertList::InsertList(Edits changes,QWidget* parent)
    : QWidget(parent), edit(std::move(changes)),bar(new QScrollBar(Qt::Vertical,this)),
      dial(":/ayaori/devices/dial.png"),on(":/ayaori/devices/power-on.png"),off(":/ayaori/devices/power-off.png"),
      onDown(":/ayaori/devices/power-on-down.png"),offDown(":/ayaori/devices/power-off-down.png") {
    setObjectName("insertList");
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAccessibleName("Ordered effects");
    setAccessibleDescription("Up or Down: select. Enter: edit. Shift: move. B: bypass. Left or Right: mix. Menu: more.");
    bar->setObjectName("insertScroll");
    bar->setStyleSheet("QScrollBar:vertical{background:#14171b;width:12px;}"
        "QScrollBar::handle:vertical{background:#58616b;border:3px solid #14171b;border-radius:4px;min-height:12px;}"
        "QScrollBar::handle:vertical:hover{background:palette(highlight);}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"
        "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:none;}");
    connect(bar,&QScrollBar::valueChanged,this,[this](int value){first=value;layoutVacancies();update();});
    scroll.setInterval(95);
    connect(&scroll,&QTimer::timeout,this,[this] {
        if (held && dragging==Grip) {
            bar->setValue(first+(last.y()<0?-1:1));
            trackMove(last);
        }
    });
}
// Real child buttons keep empty slots keyboard accessible without creating
// phantom processors. Reuse the first vacancy for the rack's append key.
void InsertList::showVacancies(Button* next,std::function<void(int,QPoint)> open){
    if(vacant.front())return;
    vacant.front()=next;
    next->setParent(this);
    for(int i=1;i<MaxFx;++i){
        auto* button=vacant[i]=new Button({},Button::Available,this);
        button->setObjectName("emptyInsert"+QString::number(i+1));
        connect(button,&Button::clicked,this,[this,open,button]{
            const int pos=button->property("fxRow").toInt();
            if(bus && button->isVisible() && !bus->full() && bus->atRow(pos)<0)
                open(pos,button->mapToGlobal(QPoint(0,button->height())));
        });
        for(auto key:{Qt::Key_Return,Qt::Key_Enter}){
            auto* hotkey=new QShortcut(QKeySequence(key),button);
            hotkey->setContext(Qt::WidgetShortcut);hotkey->setAutoRepeat(false);
            connect(hotkey,&QShortcut::activated,button,&Button::click);
        }
    }
    for(auto* button:vacant)button->hide();
    touchRows(false);
}
int InsertList::position(int index) const {
    return vacant.front()?bus->row(index):index;
}
void InsertList::layoutVacancies(){
    if(!vacant.front())return;
    int n=0;
    for(int pos=first;bus && pos<first+rows;++pos){
        if(bus->atRow(pos)>=0)continue;
        auto* button=vacant[n++];
        if(!button->property("fxRow").isValid() || button->property("fxRow").toInt()!=pos){
            button->setProperty("fxRow",pos);
            button->setText(QString("%1").arg(pos+1,2,10,QChar('0')));
            button->setAccessibleName("Slot "+button->text()+" · Add effect");
            button->setToolTip(button->accessibleName());
        }
        button->setEnabled(!bus->full());
        button->setFixedHeight(rowSize);
        button->setGeometry(0,(pos-first)*rowSize,right(),rowSize);
        button->show();
    }
    while(n<MaxFx)vacant[n++]->hide();
}
void InsertList::sync(FxBus* model,int id,int budget) {
    const bool switched=model!=bus;
    const bool revealSelection=switched || active!=id;
    if (switched || (held && (!model || !model->find(held)))) {
        scroll.stop(); held=0; target=-1;
        hover=-1; unsetCursor(); setToolTip({});
        if (auto* box=findChild<QSpinBox*>()) {
            box->blockSignals(true); box->hide(); box->deleteLater();
        }
    }
    active=id;
    bus=model;
    const int oldRows=rows;
    int total=bus?bus->count:0;
    if(vacant.front() && bus)
        total=std::max({10,bus->row(bus->count-1)+1,std::min(MaxFx,bus->count+1)});
    rows=std::min(total,std::max(1,budget/rowSize));
    setFixedHeight(rowSize*rows);
    setVisible(rows>0);
    bar->setRange(0,total-rows);
    bar->setPageStep(rows);
    bar->setVisible(bar->maximum()>0);
    if (switched) bar->setValue(0);
    if (rows && (revealSelection || rows!=oldRows)){
        reveal(active);
        // Keep the append button reachable at the end of a packed chain.
        if(vacant.front() && !bus->slotMask && bus->count>=rows &&
           bus->index(id)==bus->count-1 && !bus->full())bar->setValue(bus->count-rows+1);
    }
    layoutVacancies();
    update();
}
void InsertList::reveal(int id) {
    if (!bus || !rows) return;
    const int row=position(bus->index(id));
    if (row>=0) bar->setValue(std::clamp(first,row-rows+1,row));
}
int InsertList::right() const { return width()-(bar->maximum()>0 ? 12 : 0); }
int InsertList::current() const {
    return bus && bus->count ? std::max(0,bus->index(active)) : -1;
}
int InsertList::at(QPoint pos) const {
    if (!bus || pos.x()<0 || pos.x()>=right() || pos.y()<0 || pos.y()>=rows*rowSize) return -1;
    const int row=first+pos.y()/rowSize;
    return vacant.front()?bus->atRow(row):(row<bus->count?row:-1);
}
QRect InsertList::bounds(int id,Part part) const {
    if (!bus) return {};
    const int i=position(bus->index(id));
    if (i<first || i>=first+rows) return {};
    const int y=(i-first)*rowSize, end=right(), legend=width()>=465 ? 30 : 0;
    switch(part) {
    case Grip: return {0,y,44,rowSize};
    case Power: return {44,y,39,rowSize};
    case Name: return {83,y,end-207-legend,rowSize};
    case Mix: return {end-124-legend,y,90+legend,rowSize};
    case Menu: return {end-34,y,34,rowSize};
    }
    return {};
}
void InsertList::resizeEvent(QResizeEvent*) { bar->setGeometry(width()-12,0,12,height());layoutVacancies(); }
void InsertList::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
    const auto colors=QGuiApplication::palette();
    const bool light=studioLightFinish(colors);
    const auto accent=light?colors.highlight().color():rackAccent();
    const auto background=light?colors.base().color():rackBase();
    const auto captionTone=light?colors.color(QPalette::PlaceholderText):muted;
    const auto lettering=light?colors.windowText().color():text;
    const auto hoverFace=light?colors.button().color():steel;
    const QColor selection=QColor::fromRgbF(background.redF()*.88f+accent.redF()*.12f,
        background.greenF()*.88f+accent.greenF()*.12f,background.blueF()*.88f+accent.blueF()*.12f);
    p.fillRect(rect(),light?colors.window().color():recess);
    if (!bus) return;
    for (int i=0;i<bus->count;++i) {
        const int pos=position(i);
        if(pos<first || pos>=first+rows)continue;
        const auto& s=bus->entries[i];
        const auto grip=bounds(s.id,Grip);
        const int legend=width()>=465 ? 30 : 0;
        const auto name=bounds(s.id,Name);
        const auto mix=bounds(s.id,Mix).adjusted(legend,0,0,0);
        const int y=grip.y()+rowSize/2;
        const bool selected=s.id==active, enabled=s.enabled();
        p.fillRect(0,grip.top(),right(),rowSize-1,selected?selection:hover==i?hoverFace:background);
        if (selected) p.fillRect(0,grip.top()+1,3,rowSize-3,accent);
        p.setPen(Qt::NoPen);
        p.setBrush(light?captionTone:hover==i?muted:QColor("#636d78"));
        for (int j=-1;j<2;++j) for (int x : {10,15}) p.drawEllipse(QPointF(x,y+5*j),1.25,1.25);
        label(p,grip.adjusted(20,0,0,0),QString("%1").arg(pos+1,2,10,QChar('0')),selected?accent:captionTone,12,
              Qt::AlignCenter,QFont::Medium,true);
        const bool down=held==s.id && dragging==Power && bounds(s.id,Power).contains(last);
        const auto& original=down?(enabled?onDown:offDown):(enabled?on:off);
        const int side=std::min(36,rowSize-4);
        p.drawPixmap(QRect(63-side/2,y-side/2,side,side),switchArt(true,enabled,down,original));
        const auto* info=describeFx(s.type());
        QString title=QString::fromUtf8(info->name.data(),qsizetype(info->name.size()));
        int matches=0;
        for(int j=0;j<bus->count;++j) if(bus->entries[j].type()==s.type()) ++matches;
        if (name.width()<166) title=QStringList{"","Utility","EQ","Delay","Room","Comp","Limiter","Neptunia"}.at(int(s.type()));
        if(const auto* voice=std::get_if<devices::Neptunia>(&s.settings);voice && !voice->binarySha.empty())title+=" · AyPlug";
        if (matches>1) title+="  #"+QString::number(s.id);
        const auto font=type(14,QFont::DemiBold);
        const auto shown=QFontMetrics(font).elidedText(title,Qt::ElideRight,name.width()-10);
        label(p,name.adjusted(5,0,0,0),shown,!enabled?captionTone:selected?accent:lettering,14,
              Qt::AlignLeft|Qt::AlignVCenter,QFont::DemiBold);
        if (legend) label(p,QRect(name.right(),grip.top(),legend,rowSize),"Mix",captionTone,11);
        p.save();
        if (!enabled) p.setOpacity(.53);
        const int f=qRound(s.mix*.6);
        p.drawPixmap(QRect(mix.left()+20-side/2,y-side/2,side,side),finishArt("dial.png",dial),QRect(f%8*128,f/8*128,128,128));
        label(p,mix.adjusted(36,0,-3,0),QString::number(s.mix)+"%",s.mix==100?lettering:accent,12,
              Qt::AlignCenter,QFont::DemiBold,true);
        p.restore();
        p.setBrush(captionTone);
        p.setPen(Qt::NoPen);
        for (int k=-1;k<=1;++k) p.drawEllipse(QPointF(right()-18+6*k,y),1.65,1.65);
        if (held && dragging==Grip && pos==target) {
            const int edge=target>position(bus->index(held))?grip.bottom()-2:grip.top();
            p.fillRect(3,edge,right()-5,3,accent);
        }
    }
    focusOutline(p,this);
}
void InsertList::single(int id,int value) {
    if (!bus || !bus->find(id)) return;
    value=std::clamp(value,0,100);
    if (value==bus->find(id)->mix) return;
    edit.begin(); bus->find(id)->mix=value; edit.commit();
}
void InsertList::exact(int id) {
    if (held || findChild<QSpinBox*>()) return;
    auto* box=new QSpinBox(this);
    box->setObjectName("typeMix");
    box->setRange(0,100);
    box->setSuffix("%");
    box->setButtonSymbols(QAbstractSpinBox::NoButtons);
    box->setAlignment(Qt::AlignCenter);
    box->setGeometry(bounds(id,Mix).adjusted(1,5,-1,-5));
    box->setValue(bus->find(id)->mix);
    connect(box,&QSpinBox::editingFinished,this,[this,id,box]{
        box->blockSignals(true);
        const int n=box->value();
        box->hide(); box->deleteLater();
        single(id,n);
        setFocus();
    });
    box->show(); box->setFocus(); box->selectAll();
}
void InsertList::mousePressEvent(QMouseEvent* e) {
    auto point=e->position().toPoint();
    int row=at(point);
    if (row<0 || held) return;
    const int id=bus->entries[row].id;
    const bool knob=bounds(id,Mix).contains(point);
    if (!knob) unsetCursor();
    if (e->button()==Qt::RightButton) {
        const bool toggle=bounds(id,Power).contains(point);
        if(automation && (toggle || knob) && !e->modifiers().testFlag(Qt::ShiftModifier)){
            std::function<void()> type;
            if(knob)type=[self=QPointer<InsertList>(this),id,source=bus]{
                if(self && self->bus==source && source->find(id))self->exact(id);
            };
            if(automation(id,toggle,e->globalPosition().toPoint(),std::move(type)))return;
        }
        if (knob) exact(id); else menu(id,e->globalPosition().toPoint());
        return;
    }
    if (e->button()!=Qt::LeftButton) return;
    if (bounds(id,Power).contains(point)) {
        held=id; dragging=Power; last=point; update(); return;
    }
    if (bounds(id,Menu).contains(point)) { menu(id,mapToGlobal(bounds(id,Menu).bottomLeft())); return; }
    if (knob && e->modifiers()&Qt::AltModifier) { single(id,100); return; }
    origin=point; held=id; target=-1;
    if (knob) {
        dragging=Mix; initial=bus->find(id)->mix; setCursor(Qt::SizeVerCursor); edit.begin();
    } else dragging=Name;
}
void InsertList::trackMove(QPoint pos) {
    last=pos;
    target=first+std::clamp(pos.y()/rowSize,0,rows-1);
    if (pos.y()<0 || pos.y()>=height()) {
        if (!scroll.isActive()) scroll.start();
    } else scroll.stop();
    update();
}
void InsertList::mouseMoveEvent(QMouseEvent* e) {
    auto pos=e->position().toPoint();
    if (held && dragging==Power) {
        last=pos; update();
    } else if (held && dragging==Mix) {
        auto* s=bus->find(held);
        if (!s) return;
        const int delta=(origin.y()-pos.y())/((e->modifiers()&Qt::ControlModifier)?5:1);
        int value=std::clamp(initial+delta,0,100);
        if (s->mix!=value) { s->mix=value; edit.paint(); }
    } else if (held) {
        if (dragging!=Grip && (origin-pos).manhattanLength()<QApplication::startDragDistance()) return;
        dragging=Grip; setCursor(Qt::ClosedHandCursor); trackMove(pos);
    } else updateHover(pos);
}
void InsertList::updateHover(QPoint pos) {
    hover=at(pos);
    if (hover>=0) {
        int id=bus->entries[hover].id;
        if (bounds(id,Mix).contains(pos)) {
            setCursor(Qt::SizeVerCursor); setToolTip(automation?
                "Slot mix   ·   Drag, wheel, Alt to reset, right-click for automation or type":
                "Slot mix   ·   Drag, wheel, Alt to reset, right click to type");
        } else if (bounds(id,Power).contains(pos)) {
            setCursor(Qt::ArrowCursor); setToolTip(bus->find(id)->enabled()?"Bypass this effect":"Enable this effect");
        } else {
            unsetCursor();
            setToolTip(bounds(id,Menu).contains(pos) ? "Effect options" :
                       activate && bounds(id,Name).contains(pos) ? "Open editor   ·   Drag to reorder   ·   Right click for options" :
                       "Select or drag to reorder   ·   Shift + wheel to move   ·   Right click for options");
        }
    } else {
        unsetCursor(); setToolTip({});
    }
    update();
}
bool InsertList::cancelGesture() {
    if (!held) return false;
    drop(false);
    return true;
}
void InsertList::drop(bool apply) {
    if (!held) return;
    scroll.stop();
    const int id=held, destination=target;
    held=0; target=-1;
    unsetCursor();
    if (dragging==Mix) {
        if (apply) edit.commit(); else edit.cancel();
    } else if (dragging==Power) {
        if (apply && bounds(id,Power).contains(last)) power(id);
    } else if (apply && dragging==Grip) {
        if(moveToRow)moveToRow(id,destination);
        else reorder(id,destination);
    }
    else if (apply && (origin-last).manhattanLength()<QApplication::startDragDistance()) {
        // Hit-test both ends, including a release delivered with no move.
        // Let the name and grip move an insert, never pop an editor on drag.
        if (bounds(id,Name).contains(origin) && bounds(id,Name).contains(last)) {
            if (activate) activate(id); else choose(id);
        } else if (bounds(id,Grip).contains(origin) && bounds(id,Grip).contains(last)) choose(id);
    }
    update();
}
void InsertList::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button()!=Qt::LeftButton || !held) return;
    const auto pos=e->position().toPoint();
    QPointer<InsertList> self(this);
    last=pos; drop(true);
    // An effect-selection callback can replace or hide the current panel.
    if (self && self->isVisible()) self->updateHover(pos);
}
void InsertList::leaveEvent(QEvent*) {
    hover=-1; setToolTip({});
    if (!held) unsetCursor();
    update();
}
void InsertList::focusOutEvent(QFocusEvent* e) {
    drop(false); unsetCursor(); QWidget::focusOutEvent(e);
}
void InsertList::wheelEvent(QWheelEvent* e) {
    const int n=e->angleDelta().y();
    if (!n || held) return;
    const int d=n>0?1:-1;
    const auto pt=e->position().toPoint();
    int row=at(pt);
    if (row<0) {bar->setValue(first-d);return;}
    auto& s=bus->entries[row];
    if (e->modifiers()&Qt::ShiftModifier) reorder(s.id,row-d);
    else if (bounds(s.id,Mix).contains(pt)) single(s.id,s.mix+d);
    else bar->setValue(first-d);
}
bool InsertList::event(QEvent* e) {
    const auto kind=e->type();
    if (kind==QEvent::WindowDeactivate || kind==QEvent::Hide || kind==QEvent::TouchCancel ||
        kind==QEvent::UngrabMouse) {
        drop(false); unsetCursor();
    }
    if (!held && kind==QEvent::Enter)
        updateHover(static_cast<QEnterEvent*>(e)->position().toPoint());
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
    if (!held && kind==QEvent::DevicePixelRatioChange)
        updateHover(underMouse()?mapFromGlobal(QCursor::pos()):QPoint(-1,-1));
#endif
    if (kind==QEvent::ShortcutOverride && hasFocus() && current()>=0) {
        auto* key=static_cast<QKeyEvent*>(e);
        switch (key->key()) {
        case Qt::Key_Return: case Qt::Key_Enter:
            if (!(key->modifiers() & ~Qt::KeypadModifier)) { e->accept(); return true; }
            break;
        case Qt::Key_Delete: case Qt::Key_Menu:
        case Qt::Key_Up: case Qt::Key_Down: case Qt::Key_Right: case Qt::Key_Left:
            if (key->modifiers() & ~Qt::ShiftModifier) break;
            e->accept(); return true;
        case Qt::Key_B: if (key->modifiers()==Qt::NoModifier) {e->accept(); return true;} break;
        case Qt::Key_D: if (key->modifiers()==Qt::ControlModifier) {e->accept(); return true;} break;
        }
    }
    return QWidget::event(e);
}
void InsertList::keyPressEvent(QKeyEvent* e) {
    if (held) { if (e->key()==Qt::Key_Escape) drop(false); return; }
    const int row=current();
    if (row<0) return;
    const auto& s=bus->entries[row];
    const int d=e->key()==Qt::Key_Down ? 1 : -1;
    switch(e->key()) {
    case Qt::Key_Up: case Qt::Key_Down:
        if (e->modifiers()&Qt::ShiftModifier) reorder(s.id,row+d);
        else choose(bus->entries[std::clamp(row+d,0,bus->count-1)].id);
        break;
    case Qt::Key_Left: single(s.id,s.mix-1); break;
    case Qt::Key_Right: single(s.id,s.mix+1); break;
    case Qt::Key_B: power(s.id); break;
    case Qt::Key_Delete: remove(s.id); break;
    case Qt::Key_D: if (e->modifiers()&Qt::ControlModifier) duplicate(s.id); break;
    case Qt::Key_Menu: reveal(s.id); menu(s.id,mapToGlobal(bounds(s.id,Menu).bottomLeft())); break;
    case Qt::Key_Return: case Qt::Key_Enter:
        if (!e->isAutoRepeat() && !(e->modifiers() & ~Qt::KeypadModifier)) {
            if (activate) activate(s.id); else choose(s.id);
        }
        break;
    default: QWidget::keyPressEvent(e);
    }
}
}
