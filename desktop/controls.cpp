// SPDX-License-Identifier: GPL-3.0-only
#include "controls.hpp"
#include <QApplication>
#include <QFontDatabase>
#include <QPainterPath>
#include <cmath>

namespace ui {
QFont type(int pixels,bool bold,bool mono) {
    auto f = mono ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QApplication::font();
    f.setPixelSize(pixels);
    f.setWeight(bold ? QFont::DemiBold : QFont::Normal);
    return f;
}
void style() {
    QApplication::setStyle("Fusion");
    QPalette p;
    for (auto [role,color]:std::initializer_list<std::pair<QPalette::ColorRole,QColor>>{
        {QPalette::Window,deck},{QPalette::Base,bed},{QPalette::AlternateBase,slab},
        {QPalette::WindowText,ink},{QPalette::Button,slab},{QPalette::ButtonText,ink},
        {QPalette::Text,ink},{QPalette::Highlight,amber},{QPalette::HighlightedText,seam},
        {QPalette::PlaceholderText,low},{QPalette::ToolTipBase,bed},{QPalette::ToolTipText,ink}})
        p.setColor(role,color);
    for(auto role:{QPalette::ButtonText,QPalette::Text,QPalette::WindowText})
        p.setColor(QPalette::Disabled,role,low);
    QApplication::setPalette(p);
    QApplication::setFont(type(13));
    qApp->setStyleSheet(R"(
        QMenuBar { background:#24282e; spacing:0px; }
        QMenuBar::item { padding:7px; background:transparent; }
        QMenuBar::item:selected, QMenu::item:selected { background:#424853; color:#ffb85a; }
        QMenu { padding:4px; background:#282c32; border:1px solid #111419; }
        QMenu::item {padding:6px 26px 6px 12px;}
        QMenu::separator { background:#444952; height:1px; margin:4px 5px; }
        QToolTip {color:#eef0f3; background:#1b1e22; padding:4px; border:1px solid #41454d;}
        QLineEdit, QComboBox, QSpinBox { background:#1b1e22; padding:5px; border:1px solid #111419; border-radius:3px; }
        QLineEdit:focus,QComboBox:focus,QSpinBox:focus {border:1px solid #ffb85a;}
        QPushButton {padding:6px 12px; background:#393e46; border:1px solid #181b20; border-radius:4px;}
        QPushButton:hover {background:#494e57;}
        QPushButton:default {background:#ffb85a; color:#16191d;}
        QPushButton:focus {border:1px solid #ffb85a;}
        QSplitter::handle {background:#111419;}
        QSplitter::handle:hover {background:#ffb85a;}
        QScrollBar { background:#191c20; border:none; }
        QScrollBar:vertical { width:10px; }
        QScrollBar:horizontal { height:10px; }
        QScrollBar::handle { background:#464c55; border-radius:3px; min-height:24px; min-width:24px; }
        QScrollBar::handle:hover {background:#757c86;}
        QScrollBar::add-line, QScrollBar::sub-line {width:0;height:0;}
    )");
}
void line(QPainter& p,int x,int y,int x2,int y2,QColor c) {
    p.setPen(c); p.drawLine(x,y,x2,y2);
}
void text(QPainter& p,QRectF r,const QString& s,QColor c,int size,bool bold,Qt::Alignment a,bool mono) {
    p.setPen(c);p.setFont(type(size,bold,mono));p.drawText(r,a,s);
}
void glyph(QPainter& p,G g,QRectF r,QColor c) {
    p.save();p.setRenderHint(QPainter::Antialiasing);
    p.translate(r.topLeft());p.scale(r.width()/20.,r.height()/20.);
    p.setPen(QPen(c,1.55,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(Qt::NoBrush);
    auto path=[&](std::initializer_list<QPointF> points){p.drawPolyline(QPolygonF(points));};
    auto rect=[&](double x,double y,double w,double h){p.drawRect(QRectF(x,y,w,h));};
    auto dot=[&](double x,double y,double rad=1.5){p.setBrush(c);p.setPen(Qt::NoPen);p.drawEllipse(QPointF(x,y),rad,rad);};
    auto flip=[&]{p.translate(20,0);p.scale(-1,1);};
    auto fill=[&]{p.setBrush(c);p.setPen(Qt::NoPen);};
    auto stroke=[&](int x,int y,int a,int b){p.drawLine(x,y,a,b);};
    switch(g) {
    case G::Undo:case G::Redo:{
        if(g==G::Redo) flip();
        path({{7,4},{3,8},{7,12}});
        QPainterPath k;k.moveTo(3,8);k.lineTo(11,8);k.quadTo(17,8,17,15);p.drawPath(k);break;}
    case G::Home:stroke(4,4,4,16);path({{15,4},{7,10},{15,16},{15,4}});break;
    case G::Stop:fill();p.drawRoundedRect(QRectF(4,4,12,12),1,1);break;
    case G::Play:fill();p.drawPolygon(QPolygonF{{5,2.5},{17,10},{5,17.5}});break;
    case G::Pause:fill();rect(5,4,3.5,12);rect(12,4,3.5,12);break;
    case G::Loop:
        for(int i=0;i<2;++i){path({{3,10},{3,7},{5,5},{16,5}});path({{13,2},{16,5},{13,8}});p.translate(20,20);p.rotate(180);} break;
    case G::Browser:rect(2,3,16,14);stroke(8,3,8,17);stroke(4,6,5,6);stroke(4,9,5,9);break;
    case G::Arrange:rect(2,3,13,2.5);rect(6,9,12,2.5);rect(2,15,8,2.5);break;
    case G::Piano:rect(2,3,16,14);stroke(7,11,7,17);stroke(13,11,13,17);fill();rect(5.5,3,3,9);rect(11.5,3,3,9);break;
    case G::Automation:path({{2,15},{10,5},{18,11}});dot(2,15,2);dot(10,5,2);dot(18,11,2);break;
    case G::Mixer:for(int i=0;i<3;i++){int x=4+6*i,y=6+(i==1?5:i);stroke(x,2,x,18);p.setBrush(deck);rect(x-2,y,4,4);}break;
    case G::Folder:path({{2,16},{2,4},{8,4},{10,6},{18,6},{18,16},{2,16}});stroke(2,9,18,9);break;
    case G::Up:stroke(10,3,10,17);path({{4,9},{10,3},{16,9}});break;
    case G::Back:case G::Forward:if(g==G::Forward)flip();path({{13,4},{7,10},{13,16}});break;
    case G::Search:p.drawEllipse(QPointF(8,8),5,5);stroke(12,12,17,17);break;
    case G::Clear:stroke(5,5,15,15);stroke(5,15,15,5);break;
    case G::Phones:p.drawArc(QRectF(3,3,14,14),0,180*16);rect(3,10,3,6);rect(14,10,3,6);break;
    case G::Sound:path({{2,8},{5,8},{10,4},{10,16},{5,12},{2,12},{2,8}});for(int i:{4,7})p.drawArc(QRectF(10-i,10-i,i*2,i*2),-43*16,86*16);break;
    case G::Add:stroke(10,4,10,16);[[fallthrough]];
    case G::Minus:stroke(4,10,16,10);break;
    case G::Copy:rect(7,7,10,10);path({{4,13},{3,13},{3,3},{13,3},{13,4}});break;
    case G::Select:path({{4,2},{5,16},{9,12},{12,18},{15,16},{12,11},{17,10},{4,2}});break;
    case G::Draw:path({{3,17},{4,12},{14,2},{18,6},{8,16},{3,17}});stroke(12,4,16,8);break;
    case G::Erase:path({{3,12},{11,3},{17,9},{10,16},{6,16},{3,12}});stroke(7,8,13,13);stroke(9,16,17,16);break;
    case G::Grid:rect(2.5,2.5,15,15);for(int x:{8,13}){stroke(x,3,x,17);stroke(3,x,17,x);}break;
    case G::Ghost:p.drawArc(QRectF(3,3,14,13),0,180*16);path({{3,9},{3,17},{7,14},{10,17},{13,14},{17,17},{17,9}});dot(7,9,1.2);dot(13,9,1.2);break;
    case G::Maximize:case G::Collapse:
        for(int i=0;i<4;i++){if(g==G::Maximize)path({{3,8},{3,3},{8,3}});else path({{3,8},{8,8},{8,3}});p.translate(20,0);p.rotate(90);}break;
    case G::More:for(int x:{4,10,16})dot(x,10);break;
    case G::Settings:p.drawEllipse(QPointF(10,10),3,3);p.drawEllipse(QPointF(10,10),6.5,6.5);p.translate(10,10);for(int i=0;i<8;i++){stroke(0,-7,0,-9);p.rotate(45);}break;
    case G::Flag:path({{4,18},{4,3},{16,3},{13,7},{16,11},{4,11}});break;
    case G::Export:path({{2,12},{2,17},{18,17},{18,12}});stroke(10,2,10,13);path({{6,6},{10,2},{14,6}});break;
    case G::Save:path({{3,3},{14,3},{17,6},{17,17},{3,17},{3,3}});rect(7,3,6,5);rect(6,11,8,6);break;
    case G::Star:path({{10,2},{12.3,7},{18,8},{14,12},{15,18},{10,15},{5,18},{6,12},{2,8},{7.7,7},{10,2}});break;
    case G::Glide:rect(2,13,9,3);path({{6,13},{14,5},{18,5},{18,9},{14,5}});break;
    case G::Spectrum:
        path({{1,14},{4,5},{8,12},{11,8},{14,11},{17,7},{19,10}});
        stroke(1,17,19,17);break;
    case G::Keyboard:
        p.drawRoundedRect(QRectF(1,4,18,12),1.5,1.5);
        stroke(6,13,14,13);
        for(int x:{4,7,10,13,16})dot(x,7,.8);
        for(int x:{5,8,11,14})dot(x,10,.8);
        break;
    case G::Count:break;
    }
    p.restore();
}
Button::Button(G g,const QString& title,bool hw):symbol(g),hardware(hw) {
    setToolTip(title);setAccessibleName(title.section("\t",0,0));setFocusPolicy(Qt::StrongFocus);
    setFixedSize(34,32);setCursor(Qt::PointingHandCursor);
}
void Button::paintEvent(QPaintEvent*) {
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    auto r=QRectF(rect()).adjusted(1.5,1.5,-1.5,-1.5);
    bool active=isDown()||isChecked(),hover=underMouse()&&isEnabled();
    if(hardware) {
        QLinearGradient k(0,0,0,height());
        if(active){k.setColorAt(0,seam);k.setColorAt(.75,bed);k.setColorAt(1,slab);}
        else{k.setColorAt(0,hover?QColor("#7e8490"):QColor("#676e78"));k.setColorAt(.17,QColor("#42474f"));k.setColorAt(1,bed);}
        p.setPen(QPen(seam,1.3));p.setBrush(k);p.drawRoundedRect(r,4,4);
        p.setPen(QColor(255,255,255,active?25:72));p.drawLine(r.topLeft()+QPointF(3,1),r.topRight()+QPointF(-3,1));
    } else if(hover || isDown()) {
        p.setPen(Qt::NoPen);p.setBrush(grid);p.drawRoundedRect(r,3,3);
    }
    if(!hardware && isChecked()) p.fillRect(3,height()-2,width()-6,2,amber);
    if(hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)){
        p.setPen(amber);p.setBrush(Qt::NoBrush);p.drawRoundedRect(r,3,3);
    }
    const int size=std::min({width()-6,height()-6,height()>=44?23:20});
    glyph(p,symbol,QRectF((width()-size)*.5,(height()-size)*.5+isDown(),size,size),
          !isEnabled()?QColor("#656b75"):active?amber:hover||hardware?ink:dim);
}
Button* button(QBoxLayout* box,G g,const QString& title,std::function<void()> cb,int w,bool hw) {
    auto b=new Button(g,title,hw);b->desktopWidth=w;b->setFixedWidth(w);box->addWidget(b);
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
    auto d=new QWidget;d->setStyleSheet("background:#444951");d->setFixedSize(1,22);
    box->addSpacing(pad);box->addWidget(d);box->addSpacing(pad);
}
QLabel* label(QBoxLayout* box,QString s,QColor c,int size,bool bold,bool mono) {
    auto l=new QLabel(s);l->setFont(type(size,bold,mono));l->setTextFormat(Qt::PlainText);
    auto v=l->palette();v.setColor(QPalette::WindowText,c);l->setPalette(v);box->addWidget(l);return l;
}
QString noteName(int pitch){
    static const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return QString(names[pitch%12])+QString::number(pitch/12-1);
}
QString clipName(int t,int s){return trackName[t]+(s?" B":" A");}
}
