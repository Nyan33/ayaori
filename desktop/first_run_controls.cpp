// SPDX-License-Identifier: GPL-3.0-only
#include "first_run_controls.hpp"
#include "hardware.hpp"
#include "startup.hpp"
#include <QApplication>
#include <QButtonGroup>
#include <QGridLayout>
#include <QPainterPath>
#include <QResizeEvent>
#include <QScrollBar>
#include <QStyle>
#include <cmath>

namespace ui::setup {
namespace {
QColor mix(QColor a,QColor b,qreal t){
    return QColor::fromRgbF(a.redF()*(1-t)+b.redF()*t,a.greenF()*(1-t)+b.greenF()*t,
                            a.blueF()*(1-t)+b.blueF()*t);
}
// Re-light the actual splash texture, including its woven highlights.
// Use a transfer table: switching skins should not cost a slow colour
// conversion per pixel or lose the original brushed grain.
QPixmap backdrop(const QPalette& colors){
    const QPixmap source(":/startup/card.png");
    const auto chassis=colors.window().color();
    const auto accent=colors.highlight().color();
    if(chassis==studioFinish(Theme::Graphite).theme.chassis &&
       accent==studioFinish(Theme::Graphite).theme.accent)return source;
    const bool light=chassis.lightness()>160;
    const auto bed=colors.base().color(),key=colors.button().color();
    const auto seam=colors.shadow().color();
    const auto lower=light?mix(key,seam,.30):mix(colors.dark().color(),Qt::black,.18);
    const auto upper=light?mix(chassis,key,.28):mix(key,chassis,.18);
    std::array<QRgb,256> metal{},amber{};
    for(int y=0;y<256;++y){
        const auto shade=mix(lower,upper,std::clamp((y-8)/66.,0.,1.));
        const auto intensity=std::clamp((y-74)/135.,0.,1.);
        const auto gleam=light?mix(seam,bed,.08):mix(colors.windowText().color(),key,.32);
        metal[y]=mix(shade,gleam,intensity*.85).rgb();
        amber[y]=mix(shade,accent,std::max(.08,intensity*.82)).rgb();
    }
    auto image=source.toImage().convertToFormat(QImage::Format_ARGB32);
    for(int y=0;y<image.height();++y){
        auto* row=reinterpret_cast<QRgb*>(image.scanLine(y));
        for(int x=0;x<image.width();++x){
            const auto v=row[x];
            row[x]=(qRed(v)>qBlue(v)+4?amber:metal)[qGray(v)];
        }
    }
    return QPixmap::fromImage(std::move(image));
}
QPixmap assembledMark(){
    QPixmap mark(640,640);mark.fill(Qt::transparent);
    QPainter p(&mark);
    for(const char* item:{"Base","Shuttle","Warp","Weft","Light"})
        p.drawPixmap(0,0,QPixmap(QString(":/startup/A-%1.png").arg(item)));
    return mark;
}
void recess(QPainter& p,QRectF r,QColor fill,int radius){
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255,255,255,48));p.drawRoundedRect(r.translated(0,1.3),radius,radius);
    p.setBrush(QColor(0,0,0,156));p.drawRoundedRect(r,radius,radius);
    p.setBrush(fill);p.drawRoundedRect(r.adjusted(1.3,1.7,-1.3,-1.3),radius-1,radius-1);
}
void diode(QPainter& p,QPointF at,QColor tint,bool lit,QColor well){
    const QRectF ring(at.x()-4.5,at.y()-4.5,9,9);
    recess(p,ring,well,4);
    if(!lit)return;
    QRadialGradient glow(at,13);
    glow.setColorAt(0,tint);tint.setAlpha(0);glow.setColorAt(1,tint);
    p.setBrush(glow);p.drawEllipse(at,13,13);
    tint.setAlpha(255);
    // Raise the value of a dim LED without bleaching saturated reds to pink.
    const auto core=QColor::fromHsv(tint.hsvHue(),tint.hsvSaturation(),std::min(255,tint.value()*124/100));
    p.setBrush(core);p.drawEllipse(at,3.0,3.0);
    p.setBrush(QColor(255,255,255,164));p.drawEllipse(at-QPointF(.45,.6),1.25,1.25);
}
void noteScreen(QPainter& p,QRectF r,const FirstRunTheme& t){
    // A legible miniature of the roll and playhead, not a row of RGB dots.
    p.save();recess(p,r,t.chassis,6);
    auto grid=r.adjusted(4,4,-4,-4);
    p.setClipRect(grid);
    const qreal unit=grid.width()/16, row=grid.height()/7;
    p.setPen(Qt::NoPen);
    for(int y=0;y<7;++y){
        p.setBrush(y%2?t.chassis:t.surface);
        p.drawRect(QRectF(grid.left(),grid.top()+row*y,grid.width(),row));
    }
    const auto ink=mix(t.chassis,t.text,.18);
    for(int x=0;x<16;x+=4)p.fillRect(QRectF(grid.left()+x*unit,grid.top(),1,grid.height()),ink);
    for(auto note:std::array<QPoint,10>{{{0,5},{0,3},{2,2},{4,4},{4,1},{6,2},{8,3},{8,5},{10,4},{12,1}}}){
        const auto color=note.x()>=8?t.accent:mix(t.text,t.accent,.7);
        p.setBrush(color);p.drawRoundedRect(QRectF(grid.left()+note.x()*unit+1,grid.top()+row*note.y(),
            unit*(note.x()==12?4:2)-2,row*.85),.8,.8);
    }
    p.fillRect(QRectF(grid.left()+11*unit,grid.top(),1.1,grid.height()),t.text);
    p.restore();
}

class Swatch final : public QPushButton {
    FirstRunTheme paint;
    KeyFocus keyboard;
public:
    explicit Swatch(const FirstRunTheme& t):QPushButton(t.name),paint(t){
        setCheckable(true);setAutoDefault(false);setObjectName("setupTheme-"+t.id);
        setFont(face(13,true));setAccessibleName(t.name);
        setMinimumHeight(98);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    }
    QSize sizeHint() const override{return {154,98};}
    QSize minimumSizeHint() const override{return {125,98};}
    bool event(QEvent* e) override{keyboard.observe(e);return QPushButton::event(e);}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto bounds=QRectF(rect()).adjusted(2,2,-2,-2);
        plate(p,bounds,paint.surface,8);
        const auto offset=isDown()?1.5:0.;
        p.translate(0,offset);
        noteScreen(p,bounds.adjusted(8,8,-8,-33),paint);
        p.setFont(font());p.setPen(paint.text);
        p.drawText(bounds.adjusted(11,bounds.height()-34,-22,-2),Qt::AlignVCenter|Qt::AlignLeft,paint.name);
        diode(p,QPointF(width()-17,height()-19),paint.accent,isChecked(),mix(paint.chassis,paint.text,.18));
        p.translate(0,-offset);
        if(underMouse()||keyboard.visible(this)||isChecked()){
            p.setPen(QPen(isChecked()?palette().highlight().color():palette().windowText().color(),
                          isChecked()?2.:1.3,keyboard.visible(this)?Qt::DashLine:Qt::SolidLine));
            p.setBrush(Qt::NoBrush);p.drawRoundedRect(bounds,8,8);
        }
    }
};

class Rail final : public QWidget {
    Page& page;
    const bool updater;
public:
    Rail(Page& page,bool updater):page(page),updater(updater){
        setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Expanding);
        setFixedWidth(206);setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto color=palette().highlight().color();
        const auto area=QRectF(rect()).adjusted(1,1,-1,-1);
        const auto pallet=palette();
        const auto faceColor=pallet.button().color(),base=pallet.dark().color(),inkColor=pallet.windowText().color();
        const auto rim=pallet.shadow().color();
        const auto tray=mix(base,faceColor,.26);
        recess(p,area,tray,10);
        const QStringList labels=updater?QStringList{"Updates"}:
            QStringList{"Welcome","Updates","Appearance","Plug-ins","Ready"};
        const int active=updater?0:int(page);
        const int step=std::min(44,(height()-42)/int(labels.size()));
        for(int i=0;i<labels.size();++i){
            const int y=24+i*step;
            if(i==active){
                QLinearGradient g(8,y,200,y);
                g.setColorAt(0,mix(faceColor,color,.115));g.setColorAt(1,mix(faceColor,tray,.25));
                p.setPen(pallet.mid().color());p.setBrush(g);p.drawRoundedRect(QRectF(8,y-9,width()-16,step-4),5,5);
            }
            const auto ink=i==active?inkColor:mix(inkColor,tray,.28);
            p.setFont(face(12,false,true));p.setPen(ink);
            p.drawText(QRect(21,y-9,24,step-4),Qt::AlignVCenter,QString::number(i+1).rightJustified(2,'0'));
            p.setFont(face(14,i==active));
            p.drawText(QRect(51,y-9,width()-79,step-4),Qt::AlignVCenter,labels.at(i));
            diode(p,QPointF(width()-24,y+(step-4)/2.-9),
                  i==active?color:mix(color,tray,.37),i<=active,mix(tray,rim,.61));
        }
        // Perforated speaker mesh. Low contrast keeps the progress lamps dominant.
        const int top=26+int(labels.size())*step;
        p.setPen(Qt::NoPen);
        for(int y=top;y<height()-17;y+=7){
            for(int x=18+((y-top)/7%2)*4;x<width()-17;x+=8){
                p.setBrush(mix(tray,Qt::white,tray.lightness()>160?.78:.09));p.drawEllipse(QPointF(x,y+1.),1.8,1.8);
                p.setBrush(mix(tray,rim,.62));p.drawEllipse(QPointF(x,y),1.8,1.8);
            }
        }
    }
};
// An etched miniature of the interwoven strands from the startup plate.
// This is decoration, not a progress meter or an audio-level reading.
class Signal final : public QWidget {
public:
    Signal(){
        setFixedHeight(116);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        const auto glass=QRectF(rect()).adjusted(1.5,2,-1.5,-11);
        const auto colors=palette();
        const auto bed=colors.base().color(),rim=colors.shadow().color(),text=colors.windowText().color();
        const bool light=bed.lightness()>160;
        recess(p,glass,mix(bed,rim,.45),8);
        const auto screen=glass.adjusted(4,4,-4,-4);
        QLinearGradient film(screen.topLeft(),screen.bottomLeft());
        film.setColorAt(0,mix(bed,colors.button().color(),.72));
        film.setColorAt(.42,colors.dark().color());
        film.setColorAt(1,mix(bed,colors.mid().color(),.16));
        p.setBrush(film);p.drawRoundedRect(screen,6,6);
        p.setPen(QPen(mix(bed,text,.115),.9));
        const int half=std::max(3,width()/48);
        for(int i=-half;i<=half;++i){
            const auto x=screen.center().x()+i*(screen.width()-18)/(2*half);
            p.drawLine(QPointF(x,screen.top()+6),QPointF(x,screen.bottom()-6));
        }
        for(int j=-2;j<=2;++j){
            const auto y=screen.center().y()+j*17;
            p.drawLine(QPointF(screen.left()+7,y),QPointF(screen.right()-7,y));
        }
        auto accent=palette().highlight().color();
        if(!light && accent.lightness()<146)accent=mix(accent,Qt::white,.52);
        p.setBrush(Qt::NoBrush);
        for(int band=0;band<2;++band){
            for(int i=-8;i<=8;++i){
                QPainterPath strand;
                for(int n=0;n<=200;++n){
                    const double f=n/200.,t=f*6.28318530718;
                    const double a=std::sin(f*3.14159265359);
                    const double tone=std::sin(t*(band?2.45:1.55)+i*.109+1.35*band);
                    const double depth=(band?23:33)*(1.-i*i*.003);
                    const QPointF at(screen.left()+8+f*(screen.width()-16),screen.center().y()+a*(tone*depth+i*.44));
                    if(n==0)strand.moveTo(at);else strand.lineTo(at);
                }
                QColor c=band?accent:mix(text,bed,.28);c.setAlpha(165-std::abs(i)*10);
                p.setPen(QPen(c,i==0?1.4:.75));p.drawPath(strand);
            }
        }
        p.setPen(mix(bed,text,.12));p.drawLine(screen.topLeft()+QPointF(6,0),screen.topRight()-QPointF(6,0));
    }
};
class Panel final : public QWidget {
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto r=QRectF(rect()).adjusted(7,6,-7,-13);
        p.setPen(Qt::NoPen);
        auto shadow=palette().shadow().color().darker(216);
        shadow.setAlpha(palette().window().color().lightness()>160?16:27);
        for(int i=6;i>0;--i){
            p.setBrush(shadow);
            p.drawRoundedRect(r.adjusted(-i,6-i,i,6+i),13+i,13+i);
        }
        plate(p,r,palette().window().color());
    }
};
}

void plate(QPainter& p,QRectF r,QColor surface,int radius){
    p.save();p.setPen(Qt::NoPen);
    QLinearGradient edge(r.topLeft(),r.bottomLeft());
    edge.setColorAt(0,mix(surface,Qt::white,.50));edge.setColorAt(.07,surface.lighter(120));
    edge.setColorAt(.88,surface.darker(140));edge.setColorAt(1,surface.darker(310));
    p.setBrush(edge);p.drawRoundedRect(r,radius,radius);
    auto inner=r.adjusted(1.7,1.7,-1.7,-2.6);
    QLinearGradient face(inner.topLeft(),inner.bottomRight());
    face.setColorAt(0,mix(surface,Qt::white,.095));face.setColorAt(.60,surface);
    face.setColorAt(1,surface.darker(113));
    p.setBrush(face);p.drawRoundedRect(inner,radius-1,radius-1);p.restore();
}
QFont face(int pixels,bool bold,bool mono){
    QFont f(mono?"DM Mono":"Manrope");
    f.setPixelSize(pixels);f.setWeight(bold?QFont::Bold:QFont::Normal);
    return f;
}
QLabel* copy(const QString& text,int pixels,bool bold){
    auto* label=new QLabel(text);label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);label->setFont(face(pixels,bold));
    label->setMinimumWidth(1);label->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    return label;
}
Key::Key(QString id,QString caption,G symbol,bool primary)
    :QPushButton(caption),symbol(symbol),primary(primary){
    setObjectName(id);setAccessibleName(caption);setFont(face(14,true));
    setAutoDefault(false);setMinimumHeight(44);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
}
void Key::asSwitch(bool checked){
    lamp=true;setCheckable(true);setChecked(checked);updateGeometry();
}
QSize Key::sizeHint() const {
    const int icon=lamp?44:(symbol==G::Count?0:26);
    return {std::max(44,fontMetrics().horizontalAdvance(text())+icon+36),46};
}
QSize Key::minimumSizeHint() const{return {std::min(64,sizeHint().width()),44};}
bool Key::event(QEvent* e){keyboard.observe(e);return QPushButton::event(e);}
void Key::paintEvent(QPaintEvent*){
    QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
    drawKeyWell(p,rect());drawKeycap(p,rect().adjusted(1,1,-1,-1),isDown(),isChecked()||primary,
                                    underMouse()&&isEnabled(),false);
    auto bounds=rect().adjusted(13,0,-13,0).translated(0,isDown()?2:0);
    // The theme already defines a contrasting legend for its own keycaps.
    const auto accent=palette().highlight().color();
    const auto plain=palette().color(QPalette::Active,QPalette::WindowText);
    const QColor tint=!isEnabled()?mix(plain,palette().window().color(),.19):(primary||isChecked())?accent:plain;
    if(lamp){
        hardware::formatSwitch(p,QRect(bounds.x()-2,bounds.y(),36,bounds.height()),isChecked(),isDown(),
                               underMouse(),isEnabled());
        bounds.adjust(43,0,0,0);
    }else if(symbol!=G::Count){
        const int pair=std::min(bounds.width(),fontMetrics().horizontalAdvance(text())+26);
        const int x=bounds.left()+std::max(0,(bounds.width()-pair)/2);
        glyph(p,symbol,QRectF(x,bounds.center().y()-9,18,18),tint);
        bounds.setLeft(x+26);
    }
    if(!role.isEmpty()){
        p.setFont(face(13));p.setPen(tint);
        // Both legends belong on the flat face, never on its shaded bottom lip.
        const QRect sub(bounds.left(),bounds.center().y()+1,bounds.width(),19);
        p.drawText(sub,Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(role,Qt::ElideRight,sub.width()));
        bounds.adjust(0,0,0,-17);
    }
    p.setFont(font());p.setPen(tint);
    if(!annotation.isEmpty()){
        const auto aux=mix(plain,palette().window().color(),.14);
        p.setPen(aux);p.setFont(face(12,false,true));
        const int room=bounds.width()-fontMetrics().horizontalAdvance(text())-12;
        auto label=annotation;
        if(p.fontMetrics().horizontalAdvance(label)>room){
            label.replace("  ·  ","\n");
            p.setFont(face(11,false,true));
        }
        const int width=p.fontMetrics().boundingRect(bounds,Qt::AlignRight|Qt::AlignVCenter,label).width();
        if(width<=room){
            p.drawText(bounds,Qt::AlignVCenter|Qt::AlignRight,label);
            bounds.setRight(bounds.right()-width-8);
        }else if(!role.isEmpty()){
            // Keep the second line for the role on a compact first-run row.
            const int cap=std::max(0,std::min(width,bounds.width()/2));
            p.drawText(bounds,Qt::AlignVCenter|Qt::AlignRight,p.fontMetrics().elidedText(label,Qt::ElideRight,cap));
            bounds.adjust(0,0,-cap-6,0);
        }else{
            // Small screens: keep the name and the release state, not just
            // an apparently empty or broken version field.
            p.setFont(face(11));p.drawText(bounds.adjusted(0,18,0,0),Qt::AlignVCenter|Qt::AlignLeft,annotation);
            bounds.adjust(0,0,0,-15);
        }
        p.setFont(font());p.setPen(tint);
    }
    const auto align=lamp||symbol!=G::Count?Qt::AlignLeft:Qt::AlignHCenter;
    p.drawText(bounds,Qt::AlignVCenter|align,fontMetrics().elidedText(text(),Qt::ElideRight,bounds.width()));
    if(keyboard.visible(this)){
        p.setPen(QPen(plain,1.6));p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(rect()).adjusted(3,3,-3,-3),6,6);
    }
}
Finishes::Finishes(Theme initial,std::function<void(const FirstRunTheme&)> select){
    auto* grid=new QGridLayout(this);grid->setSpacing(8);grid->setContentsMargins(0,0,0,0);
    auto* group=new QButtonGroup(this);
    int index=0;
    for(const auto& t:firstRunThemes()){
        auto* button=new Swatch(t);caps.append(button);group->addButton(button);
        button->setChecked(initial==t.value);
        connect(button,&QPushButton::clicked,this,[select,t]{select(t);});
        grid->addWidget(button,index/3,index%3);++index;
    }
    setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
}
void Finishes::resizeEvent(QResizeEvent* e){
    const int cols=e->size().width()>=470?3:e->size().width()>=272?2:1;
    if(cols==across)return;
    across=cols;
    auto* grid=static_cast<QGridLayout*>(layout());
    for(auto* cap:caps)grid->removeWidget(cap);
    for(int i=0;i<caps.size();++i)grid->addWidget(caps.at(i),i/cols,i%cols);
    updateGeometry();
}

Shell::Shell(QWidget* parent,bool updater):QDialog(parent,Qt::Dialog|Qt::FramelessWindowHint),updater(updater){
    setObjectName(updater?"setupUpdatePrompt":"studioSetup");
    setWindowTitle(updater?"Ayaori Studio updates":"Ayaori Studio setup");
    setModal(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    auto* all=new QVBoxLayout(this);all->setSizeConstraint(QLayout::SetNoConstraint);
    all->setContentsMargins(18,13,18,10);all->setSpacing(8);
    auto* toolbar=new QWidget;toolbar->setFixedHeight(48);all->addWidget(toolbar);
    header=new QHBoxLayout(toolbar);header->setContentsMargins(66,0,0,0);
    brand=copy("Ayaori Studio",21,true);brand->setWordWrap(false);
    brand->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    brand->setAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    brand->setObjectName("setupBrand");
    rotor=assembledMark();
    header->addWidget(brand);header->addStretch();
    auto* center=new QHBoxLayout;all->addLayout(center,1);center->addStretch(1);
    panel=new Panel;panel->setMaximumSize(918,720);panel->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    center->addWidget(panel,99);center->addStretch(1);
    frame=new QHBoxLayout(panel);frame->setSpacing(24);frame->setContentsMargins(24,22,32,31);
    rail=new Rail(page,updater);rail->setObjectName("setupSteps");frame->addWidget(rail);
    plateLayout=new QVBoxLayout;frame->addLayout(plateLayout,1);plateLayout->setSpacing(10);
    scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(
        "QScrollArea, QWidget#setupContent {background: transparent; border: 0;}"
        "QScrollBar:vertical {background:palette(base);width:10px;}"
        "QScrollBar::handle:vertical {background:palette(mid);border:1px solid palette(shadow);border-radius:4px;min-height:26px;}"
        "QScrollBar::handle:vertical:hover {background:palette(highlight);}"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {height:0;}"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {background:transparent;}");
    scroll->viewport()->setAutoFillBackground(false);
    plateLayout->addWidget(scroll,1);
    content=new QWidget;content->setObjectName("setupContent");scroll->setWidget(content);
    content->setAutoFillBackground(false);controls=new QVBoxLayout(content);
    controls->setSizeConstraint(QLayout::SetMinimumSize);controls->setSpacing(10);
    controls->setContentsMargins(3,4,5,4);controls->setAlignment(Qt::AlignVCenter);
    display=new Signal;controls->addWidget(display);
    title=copy({},32,true);title->setObjectName("setupTitle");
    description=copy({},16);description->setObjectName("setupDescription");
    controls->addWidget(title);controls->addWidget(description);
    status=copy({},13,true);status->setObjectName("setupStatus");status->hide();
    transfers=new QVBoxLayout;transfers->setSpacing(6);plateLayout->addLayout(transfers);
    navigation=new QHBoxLayout;navigation->setSpacing(8);
    plateLayout->addLayout(navigation);
    setSizeGripEnabled(false);
}
void Shell::heading(Page next,QString text,QString body){
    page=next;display->setVisible((page==Page::Welcome || page==Page::Done) && height()>=490);
    title->setText(text);title->setAccessibleName(text);
    description->setText(body);description->setVisible(!body.isEmpty());
    setAccessibleDescription(text);
    rail->update();
    scroll->verticalScrollBar()->setValue(0);
}
void Shell::message(const QString& text){status->setText(text);status->setVisible(!text.isEmpty());}
void Shell::resizeEvent(QResizeEvent* e){
    QDialog::resizeEvent(e);
    const auto size=e->size();
    const bool small=size.width()<730;
    rail->setVisible(!small&&size.height()>=506);
    display->setVisible((page==Page::Welcome || page==Page::Done) && size.height()>=490);
    brand->setVisible(size.width()>600);
    const auto mark=setupMarkRect(size);
    const int edge=small?5:18;
    layout()->setContentsMargins(edge,mark.y(),edge,small?1:10);
    header->parentWidget()->setFixedHeight(mark.height());
    header->setContentsMargins(mark.x()-edge+mark.width()+4,0,0,0);
    frame->setContentsMargins(small?17:24,small?15:22,small?24:32,small?22:31);
    title->setFont(face(small?24:32,true));description->setFont(face(small?14:16));
}
void Shell::paintEvent(QPaintEvent*){
    QPainter p(this);p.setRenderHints(QPainter::SmoothPixmapTransform|QPainter::Antialiasing);
    const auto colors=palette();
    if(card.isNull() || cardTone!=colors.window().color() || cardAccent!=colors.highlight().color()){
        card=backdrop(colors);cardTone=colors.window().color();cardAccent=colors.highlight().color();
    }
    p.fillRect(rect(),colors.button());
    drawStartupCard(p,size(),card);
    p.drawPixmap(setupMarkRect(size()),rotor);
}
}
