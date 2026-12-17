// SPDX-License-Identifier: GPL-3.0-only
#include "controls.hpp"
#include "preferences.hpp"
#include "studio_finish.hpp"
#include <QApplication>
#include <QFontDatabase>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QPainterPath>
#include <cmath>

namespace ui {
QFont type(int pixels,bool bold,bool mono) {
    auto f = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QApplication::font();
    f.setPixelSize(pixels);
    f.setWeight(bold ? QFont::DemiBold : QFont::Normal);
    return f;
}
QColor themeAccent(Theme id,Accent accent){
    const auto& finish=studioFinish(id);
    if(finish.light){
        switch(accent){
        case Accent::Amber:return QColor("#7e3c00");
        case Accent::Sky:return QColor("#065493");
        case Accent::Mint:return QColor("#005949");
        case Accent::Lilac:return QColor("#62418a");
        case Accent::Rose:return QColor("#912747");
        default:return finish.theme.accent;
        }
    }
    switch(accent){
    case Accent::Amber:return QColor("#ffb85a");
    case Accent::Sky:return QColor("#8acaff");
    case Accent::Mint:return QColor("#7cd9b6");
    case Accent::Lilac:return QColor("#c1abff");
    case Accent::Rose:return QColor("#ff9ea9");
    default:return finish.theme.accent;
    }
}
void style() {
    QApplication::setStyle("Fusion");
    QApplication::setFont(type(13));
    applyTheme(Theme::Graphite,Accent::Automatic);
}
void applyTheme(Theme id,Accent accent){
    const auto& colors=studioFinish(id);
    deck=colors.theme.chassis;slab=colors.theme.surface;bed=colors.bed;floorInk=colors.floor;
    ink=colors.theme.text;dim=colors.secondary;low=colors.muted;
    const auto onAccent=colors.light?QColor("#ffffff"):colors.seam;
    seam=colors.seam;grid=colors.grid;amber=themeAccent(id,accent);
    trackColor.back()=amber;
    QPalette p;
    for (auto [role,color]:std::initializer_list<std::pair<QPalette::ColorRole,QColor>>{
        {QPalette::Window,deck},{QPalette::Base,bed},{QPalette::AlternateBase,slab},
        {QPalette::Dark,floorInk},{QPalette::Shadow,seam},{QPalette::Mid,grid},
        {QPalette::Light,colors.light?amber.darker(110):amber.lighter(115)},{QPalette::Link,amber},
        {QPalette::WindowText,ink},{QPalette::Button,slab},{QPalette::ButtonText,ink},
        {QPalette::Text,ink},{QPalette::Highlight,amber},{QPalette::HighlightedText,onAccent},
        {QPalette::PlaceholderText,low},{QPalette::ToolTipBase,bed},{QPalette::ToolTipText,ink}})
        p.setColor(role,color);
    for(auto role:{QPalette::ButtonText,QPalette::Text,QPalette::WindowText})
        p.setColor(QPalette::Disabled,role,low);
    qApp->setProperty("ayaoriHardwareFinish",
        id==Theme::Graphite || id==Theme::Olive ? QString{} : colors.theme.id);
    QApplication::setPalette(p);
    auto rules=QStringLiteral(R"(
        QMenuBar { background:transparent; spacing:0px; padding:0px; border:none; }
        QMenu { padding:5px; background:#24282e; border:1px solid #111419; }
        QMenu::item { padding:7px 30px 7px 12px; border-radius:3px; }
        QMenu::item:selected { background:palette(highlight); color:palette(highlighted-text); }
        QMenu::item:disabled { color:palette(placeholder-text); }
        QMenu::separator { background:#41454d; height:1px; margin:4px 6px; }
        QToolTip {color:palette(window-text); background:#1b1e22; padding:4px; border:1px solid #41454d;}
        QLineEdit, QComboBox, QSpinBox { background:#1b1e22; padding:5px; border:1px solid #111419; border-radius:3px; }
        QLineEdit:focus,QComboBox:focus,QSpinBox:focus {border:1px solid #ffb85a;}
        QPushButton {padding:6px 12px; background:#393e46; border:1px solid #181b20; border-radius:4px;}
        QPushButton:hover {background:#494e57;}
        QPushButton:default {background:#ffb85a; color:palette(highlighted-text);}
        QPushButton:focus {border:1px solid #ffb85a;}
        QSplitter::handle {background:#111419;}
        QSplitter::handle:hover {background:#ffb85a;}
        QScrollBar { background:#191c20; border:none; }
        QScrollBar:vertical { width:10px; }
        QScrollBar:horizontal { height:10px; }
        QScrollBar::handle { background:#464c55; border-radius:3px; min-height:24px; min-width:24px; }
        QScrollBar::handle:hover {background:#757c86;}
        QScrollBar::add-line, QScrollBar::sub-line {width:0;height:0;}
        QTabWidget#preferencesTabs::pane { border:1px solid palette(shadow); background:palette(base); }
        QTabBar#preferencesPages::tab, QTabBar#browserPages::tab, QTabBar#projectKinds::tab {
            color:palette(window-text); background:palette(dark); padding:7px 10px;
            border-bottom:2px solid palette(dark); }
        QTabBar#preferencesPages::tab:selected, QTabBar#browserPages::tab:selected, QTabBar#projectKinds::tab:selected {
            color:palette(window-text); border-color:palette(highlight); background:palette(base); }
        QTabBar#preferencesPages::tab:hover, QTabBar#browserPages::tab:hover, QTabBar#projectKinds::tab:hover { color:palette(light); }
        QWidget#browser { background:palette(base); }
        QPushButton#catalogApply:enabled, QPushButton#scanRoots:enabled, QPushButton#saveOptions:enabled {
            color:palette(highlighted-text);background:palette(highlight);font-weight:600; }
        QPushButton#catalogApply:hover:enabled, QPushButton#scanRoots:hover:enabled, QPushButton#saveOptions:hover:enabled {
            background:palette(light); }
        QListWidget#libraryRoots, QListWidget#sampleRoots {
            background:palette(dark);border:1px solid palette(shadow); }
        QListWidget#libraryRoots::item, QListWidget#sampleRoots::item { padding-left:8px; }
        QListWidget#libraryRoots::item:selected, QListWidget#sampleRoots::item:selected {
            background:palette(mid);color:palette(window-text); }
    )");
    rules.replace("#ffb85a",amber.name()).replace("#24282e",deck.name())
         .replace("#1f2227",bed.name()).replace("#30343b",slab.name())
         .replace("#1b1e22",floorInk.name()).replace("#191c20",floorInk.name())
         .replace("#111419",seam.name()).replace("#41454d",grid.name())
         .replace("#393e46",slab.lighter(116).name()).replace("#494e57",grid.lighter(112).name());
    // QSS's palette() parser has no placeholder-text role in older Qt.
    rules.replace("palette(placeholder-text)",low.name());
    if(colors.light){
        rules.replace("#464c55",grid.darker(123).name()).replace("#757c86",seam.name())
             .replace("#181b20",seam.name());
    }
    qApp->setStyleSheet(rules);
    // Secondary labels need to follow an instant preview, too. Never rewrite
    // a plug-in's own palette or assign a role to an authored track colour.
    for(auto* w:QApplication::allWidgets()){
        const auto role=w->property("ayaoriCaption").toInt();
        if(!role)continue;
        auto v=w->palette();
        v.setColor(QPalette::WindowText,role==1?dim:role==2?low:amber);
        w->setPalette(v);
    }
    // Custom-painted grids use the same palette as native Qt controls.
    for(auto* widget:QApplication::topLevelWidgets())widget->update();
}
void line(QPainter& p,int x,int y,int x2,int y2,QColor c) {
    p.setPen(c); p.drawLine(x,y,x2,y2);
}
void text(QPainter& p,QRectF r,const QString& s,QColor c,int size,bool bold,Qt::Alignment a,bool mono) {
    p.setPen(c);p.setFont(type(size,bold,mono));p.drawText(r,a,s);
}
// Original Ayaori symbols share a 20-unit drawing grid. Avoid raster caches:
// the target device may change scale while a Studio window stays open.
void glyph(QPainter& p,G g,QRectF r,QColor c,bool latched) {
    if(r.isEmpty() || g==G::Count)return;
    const auto side=std::min(r.width(),r.height());
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(r.center());
    p.scale(side/20.,side/20.);
    p.translate(-10,-10);
    auto pen=[&](qreal width=1.85){
        p.setPen(QPen(c,width,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
    };
    pen();
    auto path=[&](std::initializer_list<QPointF> points){p.drawPolyline(QPolygonF(points));};
    auto rect=[&](double x,double y,double w,double h){p.drawRect(QRectF(x,y,w,h));};
    auto dot=[&](double x,double y,double rad=1.5){
        p.setBrush(c);p.setPen(Qt::NoPen);p.drawEllipse(QPointF(x,y),rad,rad);
    };
    auto flip=[&]{p.translate(20,0);p.scale(-1,1);};
    auto fill=[&]{p.setBrush(c);p.setPen(Qt::NoPen);};
    auto stroke=[&](double x,double y,double a,double b){p.drawLine(QPointF(x,y),QPointF(a,b));};
    // Hard-edged inlays have to land on *physical* pixel boundaries. In
    // particular, 125% puts odd-width separators at a fractional origin.
    auto block=[&](qreal x,qreal y,qreal w,qreal h,qreal radius=.5){
        QRectF box(x,y,w,h);
        const auto tx=p.deviceTransform();
        if(tx.type()<=QTransform::TxScale && tx.isInvertible()){
            const auto mapped=tx.mapRect(box);
            const auto pixels=QRectF(mapped.topLeft().toPoint(),mapped.bottomRight().toPoint());
            if(!pixels.isEmpty())box=tx.inverted().mapRect(pixels);
        }
        fill();
        p.drawRoundedRect(box,radius,radius);
    };
    switch(g) {
    case G::Undo:case G::Redo:{
        if(g==G::Redo)flip();
        path({{7,4},{3,8},{7,12}});
        QPainterPath k;k.moveTo(3,8);k.lineTo(11,8);k.quadTo(17,8,17,15);p.drawPath(k);break;}
    case G::Home:
        block(3,3,2,14);
        p.drawPolygon(QPolygonF{{7,10},{16,3.5},{16,16.5}});
        break;
    case G::Stop:block(4,4,12,12,1.15);break;
    case G::Play:fill();p.drawPolygon(QPolygonF{{5,2.5},{17.5,10},{5,17.5}});break;
    case G::Pause:block(4,3.5,4,13);block(12,3.5,4,13);break;
    case G::Metronome: {
        // The escapement has a real opening for the arm. Keep its silhouette
        // separate from the weight; on engagement a solid foot locks in.
        pen(1.8);
        path({{2.5,17},{6.65,3},{10.1,3},{11.1,6.2}});
        path({{13.0,12},{14.5,17},{2.5,17}});
        pen(1.95);stroke(8.6,13.3,17.2,3.6);
        pen(2.6);stroke(13.5,5.6,15.5,7.35);
        if(latched)block(3.5,14,10,3,.6);
        break;
    }
    case G::Follow: {
        // Echo the five-sided playhead cap in Arrangement, not a Play triangle.
        pen(1.95);stroke(5,7,5,17);
        fill();p.drawPolygon(QPolygonF{{1.8,2.5},{8.2,2.5},{8.2,5.5},{5,8.5},{1.8,5.5}});
        if(latched){
            block(5,10,9,2,.4);
            p.drawPolygon(QPolygonF{{12,5.6},{18.4,11},{12,16.4}});
        }else{
            pen(1.95);stroke(8.8,11,17,11);
            path({{13.4,7.3},{17.3,11},{13.4,14.7}});
        }
        break;
    }
    case G::Loop:{
        // A pair of horizontal returns, not the circular library refresh.
        // Leave daylight between each hook and the opposite arrowhead.
        pen(2.15);
        QPainterPath turn;
        turn.moveTo(3,9);turn.quadTo(3,5,7,5);turn.lineTo(16.5,5);
        for(int i=0;i<2;++i){
            p.drawPath(turn);
            path({{13.5,2},{16.5,5},{13.5,8}});
            p.translate(20,20);p.rotate(180);
        }
        break;}
    case G::Rescan:
        p.drawArc(QRectF(3,3,14,14),42*16,293*16);
        path({{11.5,5.5},{16,5.5},{16,1.5}});
        break;
    case G::Browser:
        path({{2,16},{2,4},{8,4},{10,6},{18,6},{18,16},{2,16}});
        stroke(7,7.5,7,16);
        break;
    case G::Arrange:
        block(2,3,6,3);block(10,3,5,3);
        block(7,8.5,11,3);block(2,14,9,3);
        break;
    case G::Piano:
        pen(1.65);
        p.drawRoundedRect(QRectF(2,3.5,16,13),.7,.7);
        stroke(7,10,7,16);stroke(13,10,13,16);
        block(5.5,4,3,7);block(11.5,4,3,7);
        break;
    case G::Automation:
        path({{3,15},{10,5},{17,11}});
        dot(3,15,2.3);dot(10,5,2.3);dot(17,11,2.3);
        break;
    case G::Mixer:
        for(int i=0;i<3;++i){
            const int x=4+6*i,y=i==0?7:i==1?13:9;
            pen(1.65);stroke(x,3,x,17);
            block(x-2.5,y-2,5,4,.85);
        }
        break;
    case G::Folder:
        path({{2,15},{2,4},{8,4},{10,6},{16,6}});
        path({{2,16},{4,9},{18,9},{16,16},{2,16}});
        break;
    case G::Up:stroke(10,3,10,17);path({{4,9},{10,3},{16,9}});break;
    case G::Back:case G::Forward:if(g==G::Forward)flip();path({{13,4},{7,10},{13,16}});break;
    case G::Return:
        path({{8,6},{3,11},{8,16}});
        path({{3,11},{17,11},{17,4}});
        break;
    case G::Search:p.drawEllipse(QPointF(8,8),5,5);stroke(12,12,17,17);break;
    case G::Clear:stroke(5,5,15,15);stroke(5,15,15,5);break;
    case G::Phones:
        p.drawArc(QRectF(3,3,14,14),0,180*16);
        block(2,10,4,7,1);block(14,10,4,7,1);break;
    case G::Sound:
        path({{2,8},{5,8},{9,4},{9,16},{5,12},{2,12},{2,8}});
        for(int i:{4,7})p.drawArc(QRectF(10-i,10-i,i*2,i*2),-43*16,86*16);
        break;
    case G::Add:stroke(10,4,10,16);[[fallthrough]];
    case G::Minus:stroke(4,10,16,10);break;
    case G::Copy:rect(7,7,10,10);path({{4,13},{3,13},{3,3},{13,3},{13,4}});break;
    case G::Select:
        path({{4,2},{5,16},{9,12},{12,18},{15,16},{12,11},{17,10},{4,2}});
        break;
    case G::Draw:
        pen(2);
        path({{3,17},{4,12.5},{14,2.5},{17.5,6},{7.5,16},{3,17}});
        stroke(11.5,5,15,8.5);break;
    case G::Erase:
        path({{3,12},{11.5,3.5},{17,9},{10,16},{7,16},{3,12}});
        stroke(7.5,7.5,13,13);stroke(10,16,17,16);break;
    case G::Grid:rect(2.5,2.5,15,15);for(int x:{8,13}){stroke(x,3,x,17);stroke(3,x,17,x);}break;
    case G::Ghost:{
        QPainterPath outline;
        outline.moveTo(3,16.5);outline.lineTo(3,9);outline.arcTo(3,2.5,14,13,180,-180);
        outline.lineTo(17,16.5);outline.lineTo(13.5,14);outline.lineTo(10,17);
        outline.lineTo(6.5,14);outline.closeSubpath();
        p.drawPath(outline);dot(7.5,9,1.25);dot(12.5,9,1.25);break;}
    case G::Maximize:case G::Collapse:
        for(int i=0;i<4;i++){if(g==G::Maximize)path({{3,8},{3,3},{8,3}});else path({{3,8},{8,8},{8,3}});p.translate(20,0);p.rotate(90);}break;
    case G::More:for(int x:{4,10,16})dot(x,10,1.7);break;
    case G::Settings:{
        // An actual toothed wheel instead of rays around a small circle.
        QPainterPath gear;
        QTransform turn;turn.translate(10,10);
        gear.moveTo(turn.map(QPointF(-2.5,-5.7)));
        for(int i=0;i<8;++i){
            gear.lineTo(turn.map(QPointF(-1.6,-6.2)));
            gear.lineTo(turn.map(QPointF(-1.4,-8)));
            gear.lineTo(turn.map(QPointF(1.4,-8)));
            gear.lineTo(turn.map(QPointF(1.6,-6.2)));
            gear.lineTo(turn.map(QPointF(2.5,-5.7)));
            turn.rotate(45);
        }
        gear.closeSubpath();gear.addEllipse(QPointF(10,10),3.65,3.65);
        p.fillPath(gear,c);break;}
    case G::Flag:path({{4,18},{4,3},{16,3},{13,7},{16,11},{4,11}});break;
    case G::Export:path({{2,12},{2,17},{18,17},{18,12}});stroke(10,2,10,13);path({{6,6},{10,2},{14,6}});break;
    case G::Save:path({{3,3},{14,3},{17,6},{17,17},{3,17},{3,3}});rect(7,3,6,5);rect(6,11,8,6);break;
    case G::Star:path({{10,2},{12.3,7},{18,8},{14,12},{15,18},{10,15},{5,18},{6,12},{2,8},{7.7,7},{10,2}});break;
    case G::Glide:{
        // Mirror the negative triangular cut-out in Roll::paintSlides.
        QPainterPath note;
        note.addRoundedRect(QRectF(3,5,14,10),1.1,1.1);
        note.moveTo(8.5,13);note.lineTo(15,6.5);note.lineTo(15,13);note.closeSubpath();
        p.fillPath(note,c);break;}
    case G::Spectrum:
        path({{2,14},{5,5},{8,12},{11,8},{14,11},{17,7},{18,10}});
        stroke(2,17,18,17);break;
    case G::Keyboard:
        p.drawRoundedRect(QRectF(1.5,4,17,12),1.5,1.5);
        stroke(6,13,14,13);
        for(int x:{4,7,10,13,16})dot(x,7,.8);
        for(int x:{5,8,11,14})dot(x,10,.8);
        break;
    case G::PitchSnap:
        // A pitched note docking against the middle of three scale steps.
        stroke(8,4,8,13);
        stroke(8,4,11,5.5);
        stroke(14,6,17,6);stroke(11,11,17,11);stroke(14,16,17,16);
        fill();p.drawEllipse(QRectF(1.5,10.5,7.5,6));
        break;
    case G::Magnet:{
        QPainterPath magnet;
        magnet.moveTo(3,3);magnet.lineTo(3,10);magnet.arcTo(3,3,14,14,180,180);
        magnet.lineTo(17,3);magnet.lineTo(13,3);magnet.lineTo(13,10);
        magnet.arcTo(7,7,6,6,0,-180);magnet.lineTo(7,3);magnet.closeSubpath();
        p.drawPath(magnet);stroke(3,7,7,7);stroke(13,7,17,7);break;}
    case G::Capture: {
        // A rotary pointer and a separate target: hollow at rest, solid when armed.
        pen(1.9);
        p.drawEllipse(QPointF(8,12),5.95,5.95);
        pen(2.15);
        if(latched)stroke(8,12,10.8,9.2);
        else stroke(8,12,5.45,9.1);
        const QPolygonF target{{15.6,1.0},{19.0,4.4},{15.6,7.8},{12.2,4.4}};
        if(latched)fill();else pen(1.45);
        p.drawPolygon(target);
        break;
    }

    case G::Count:break;
    }
    p.restore();
}


Notice::Notice(QWidget* owner) : QLabel(owner) {
    setObjectName("notice");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setTextFormat(Qt::PlainText);
    setWordWrap(true);
    setFont(type(13));
    setStyleSheet("QLabel#notice {padding:9px 13px; border:1px solid #515963; "
                  "border-radius:4px; background:palette(base); color:palette(window-text);}");
    expiry.setSingleShot(true);
    connect(&expiry,&QTimer::timeout,this,&QLabel::hide);
    hide();
}
void Notice::setText(const QString& message) {
    QLabel::setText(message);
    if(message.isEmpty()){ expiry.stop(); hide(); return; }
    place();raise();show();
    expiry.start(std::clamp(int(message.size())*55,2400,6000));
}
void Notice::place() {
    auto owner=parentWidget();
    const int w=std::min({owner->width()-32,540,fontMetrics().horizontalAdvance(text())+36});
    const int h=std::max(36,heightForWidth(w));
    setGeometry(owner->width()-w-16,owner->height()-h-16,w,h);
}

void drawKeycap(QPainter& painter,QRect target,bool down,bool latched,bool hovered,bool focused){
    if(target.isEmpty())return;
    const QPixmap art=finishedHardware(down?":/ayaori/devices/key-down.png":
                      latched?":/ayaori/devices/key-latched.png":":/ayaori/devices/key-up.png");
    if(art.isNull())return;
    const int edge=art.width()/4;
    const int side=std::min(target.width()/2,qRound(double(edge)*target.height()/art.height()));
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    // Axis-aligned adjacent slices share an exact edge at fractional DPI.
    painter.setRenderHint(QPainter::Antialiasing,false);
    auto slice=[&](int x,int width,int source,int span){
        painter.drawPixmap(QRect(target.left()+x,target.top(),width,target.height()),art,
                           QRect(source,0,span,art.height()));
    };
    slice(0,side,0,edge);
    slice(side,target.width()-2*side,edge,art.width()-2*edge);
    slice(target.width()-side,side,art.width()-edge,edge);
    painter.setRenderHint(QPainter::Antialiasing);
    const auto inset=QRectF(target).adjusted(1.5,1.5,-1.5,-1.5);
    if(hovered && !down){
        painter.setPen(Qt::NoPen);painter.setBrush(QColor(255,255,255,18));
        painter.drawRoundedRect(inset,4,4);
    }
    if(focused){
        painter.setPen(QPen(ink,1.4));painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(inset,4,4);
    }
    painter.restore();
}
void drawKeyWell(QPainter& painter,QRect target){
    // Cut a fixed seat into the panel. Light catches its lower lip, while
    // the upper wall stays in shadow even when the key itself travels.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    const auto outer=QRectF(target).adjusted(.7,0.,-.7,0.);
    QLinearGradient lip(outer.topLeft(),outer.bottomLeft());
    lip.setColorAt(0.,deck.darker(216));
    lip.setColorAt(.42,deck.darker(139));
    lip.setColorAt(.90,slab.lighter(118));
    lip.setColorAt(1.,slab.lighter(162));
    painter.setBrush(lip);
    painter.drawRoundedRect(outer,5.5,5.5);
    const auto well=outer.adjusted(1.05,1.,-1.05,-1.25);
    QLinearGradient wall(well.topLeft(),well.bottomLeft());
    wall.setColorAt(0.,seam.darker(180));
    wall.setColorAt(.28,seam);
    wall.setColorAt(1.,floorInk);
    painter.setBrush(wall);
    painter.drawRoundedRect(well,4.6,4.6);
    painter.restore();
}
KeyBank::KeyBank(const QString& name){
    setObjectName(name);
    setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
    keys=row(this);
    keys->setContentsMargins(2,0,2,0);
}
void KeyBank::paintEvent(QPaintEvent*){
    QPainter p(this);
    drawKeyWell(p,rect());
}
void KeyFocus::observe(const QEvent* e){
    switch(e->type()){
    case QEvent::FocusIn:
        switch(static_cast<const QFocusEvent*>(e)->reason()){
        case Qt::TabFocusReason:case Qt::BacktabFocusReason:case Qt::ShortcutFocusReason:
            active=true;break;
        case Qt::PopupFocusReason:case Qt::ActiveWindowFocusReason:
            break; // Returning from a menu or another window.
        default:active=false;break;
        }
        break;
    case QEvent::MouseButtonPress:case QEvent::MouseButtonDblClick:
    case QEvent::TouchBegin:case QEvent::Hide:active=false;break;
    default:break;
    }
}
Button::Button(G g,const QString& title,bool hw):symbol(g),hardware(hw) {
    const auto action=title.section('\t',0,0).replace(" · "," • ");
    setToolTip(title);
    setAccessibleName(action.section(" • ",0,0));
    QStringList hints;
    if(action.contains(" • "))hints.append(action.section(" • ",1));
    if(title.contains('\t'))hints.append("Shortcut: "+title.section('\t',1));
    setAccessibleDescription(hints.join(". "));
    setFocusPolicy(Qt::StrongFocus);
    setFixedSize(34,32);setCursor(Qt::ArrowCursor);
}
bool Button::event(QEvent* event){
    keyboard.observe(event);
    // Only keyboard navigation reserves Space. A click on a transport
    // control must leave Space available to play/pause the song.
    const auto kind=event->type();
    if((kind==QEvent::ShortcutOverride || kind==QEvent::KeyPress || kind==QEvent::KeyRelease)
            && isEnabled() && keyboard.visible(this)){
        auto* key=static_cast<QKeyEvent*>(event);
        const auto code=key->key();
        if(!(key->modifiers() & ~Qt::KeypadModifier)
                && (code==Qt::Key_Space || code==Qt::Key_Return || code==Qt::Key_Enter)){
            event->accept();
            if(kind==QEvent::ShortcutOverride || key->isAutoRepeat())return true;
            if(code!=Qt::Key_Space){
                if(kind==QEvent::KeyPress){
                    if(menu() && popupMode()==QToolButton::InstantPopup)showMenu();
                    else click();
                }
                return true;
            }
            // Let QToolButton keep native Space press/release behaviour.
        }
    }
    return QToolButton::event(event);
}
void Button::paintEvent(QPaintEvent*) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    auto r=QRectF(rect()).adjusted(1.5,1.5,-1.5,-1.5);
    const bool active=isDown()||isChecked(),hover=underMouse()&&isEnabled();
    const bool focused=keyboard.visible(this);
    if(hardware){
        const bool menu=symbol==G::More;
        if(menu)drawKeyWell(p,rect());
        const int edge=menu?3:banked?1:0;
        const int inset=edge?2:0;
        drawKeycap(p,rect().adjusted(edge,inset,-edge,-inset),isDown(),isChecked(),hover,focused);
    }
    else if(hover || isDown()) {
        p.setPen(Qt::NoPen);p.setBrush(grid);p.drawRoundedRect(r,3,3);
    }
    if(!hardware && isChecked()) p.fillRect(3,height()-2,width()-6,2,isEnabled()?amber:low);
    if(!hardware && focused){
        p.setPen(QPen(ink,1.4));p.setBrush(Qt::NoBrush);p.drawRoundedRect(r,3,3);
    }
    const int size=std::min({width()-6,height()-6,height()>=44?23:20});
    const auto color=!isEnabled()?low:active?(deck.lightness()>127?amber:amber.lighter(108)):hover||hardware?ink:dim;
    if(symbol==G::Glide && width()>=68){
        // Keep the triangle on compact/touch layouts, but make the
        // desktop tool discoverable even on a track with no glide.
        const auto labelColor=isEnabled()?color:dim;
        glyph(p,symbol,QRectF(6,(height()-size)*.5+isDown(),size,size),labelColor,isChecked());
        p.setFont(type(11,true));p.setPen(labelColor);
        p.drawText(QRect(25,isDown(),width()-30,height()),Qt::AlignCenter,"Slide");
    }else glyph(p,symbol,QRectF((width()-size)*.5,(height()-size)*.5+isDown(),size,size),color,isChecked());
    // An independent latch has an inlaid witness mark. Mutually exclusive
    // editor/tool keys use just the lowered cap, even with colour turned off.
    if(hardware && isChecked() && isEnabled() &&
            (symbol==G::Loop || symbol==G::Metronome || symbol==G::Follow || symbol==G::Capture ||
             symbol==G::Browser || symbol==G::Ghost ||
             symbol==G::PitchSnap || symbol==G::Keyboard)){
        p.setPen(Qt::NoPen);p.setBrush(color);
        p.drawRoundedRect(QRectF(5,height()/2.-2.5,2,5),1,1);
    }
}

Button* button(QBoxLayout* box,G g,const QString& title,std::function<void()> cb,int w,bool hw) {
    auto b=new Button(g,title,hw);b->desktopWidth=w;b->setFixedWidth(w);box->addWidget(b);
    b->banked=dynamic_cast<KeyBank*>(box->parentWidget())!=nullptr;
    QObject::connect(b,&QToolButton::clicked,b,[cb]{cb();});
    return b;
}
template<class T> T* layout(QWidget* owner,int m,int s) {
    auto b=new T(owner);b->setContentsMargins(m,m,m,m);b->setSpacing(s);return b;
}
QHBoxLayout* row(QWidget* o,int m,int s){return layout<QHBoxLayout>(o,m,s);}
QVBoxLayout* column(QWidget* o,int m,int s){return layout<QVBoxLayout>(o,m,s);}
QWidget* bar(QBoxLayout* box,int height){
    auto b=new QWidget;b->setFixedHeight(height);box->addWidget(b);return b;
}
void gap(QBoxLayout* box,int pad) {
    auto d=new QWidget;d->setStyleSheet("background:palette(mid)");d->setFixedSize(1,22);
    box->addSpacing(pad);box->addWidget(d);box->addSpacing(pad);
}
QLabel* label(QBoxLayout* box,QString s,QColor c,int size,bool bold,bool mono) {
    auto l=new QLabel(s);l->setFont(type(size,bold,mono));l->setTextFormat(Qt::PlainText);
    if(c!=ink){
        if(c==dim || c==low || c==amber)l->setProperty("ayaoriCaption",c==dim?1:c==low?2:3);
        auto v=l->palette();v.setColor(QPalette::WindowText,c);l->setPalette(v);
    }
    box->addWidget(l);return l;
}
QString noteName(int pitch){
    static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return QString(names[pitch%12])+QString::number(pitch/12-1);
}
}
