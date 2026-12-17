// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "drum_labels.hpp"
#include <QActionGroup>
#include <QMenu>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
// Keep this a real key for keyboard focus, touch and accessibility. An
// editor's corner menu is deliberately not another global transport mode.
class ViewKey final : public Button {
public:
    ViewKey(QWidget* owner,const QString& id,const QString& title)
        :Button(G::More,title,true){
        setParent(owner);setObjectName(id);
        setPopupMode(QToolButton::InstantPopup);setMenu(new QMenu(this));
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        drawKeycap(p,rect(),isDown(),false,underMouse(),keyboard.visible(this));
        const auto middle=QRectF(rect()).center()+QPointF(0,isDown()?1.:0.);
        const auto radius=height()>=42?6.:4.;
        p.setPen(QPen(isDown()?amber:ink,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{middle+QPointF(-radius,-radius*.4),middle+QPointF(0,radius*.5),
                                  middle+QPointF(radius,-radius*.4)});
    }
};
QAction* entry(QMenu* menu,const char* id,const char* label,auto fn){
    auto* a=menu->addAction(QString::fromUtf8(label),menu,fn);
    a->setObjectName(QString::fromLatin1(id));return a;
}
void touchMode(QMenu* menu,bool touch){
    menu->setStyleSheet(touch?"QMenu::item {padding:13px 22px 13px 14px;}":"");
}
}
void Arrangement::installViewMenu(){
    viewKey=new ViewKey(this,"arrangementView","Arrangement view · Time zoom and track height");
    auto* panel=viewKey->menu();
    auto zoom=[this](bool in){
        if(range || curve || block || audioDrag || hand)return;
        page.zoom(span()/2,span(),in);syncTimeline();update();
    };
    auto* in=entry(panel,"timeIn","Zoom in time",[zoom]{zoom(true);});
    auto* out=entry(panel,"timeOut","Zoom out time",[zoom]{zoom(false);});
    entry(panel,"timeFit","Fit song",[this]{fitSong();});
    panel->addSeparator();
    auto height=[this](int value){
        if(hand || range || curve || block || audioDrag)return;
        // Anchor the first visible track and its fractional row offset.
        const double first=double(scroll->value())/lineHeight();
        rowZoom=std::clamp(value,-2,6);sync();
        scroll->setValue(int(std::lround(first*lineHeight())));
    };
    auto* taller=entry(panel,"rowsTaller","Taller tracks",[this,height]{height(rowZoom+1);});
    auto* shorter=entry(panel,"rowsShorter","Shorter tracks",[this,height]{height(rowZoom-1);});
    entry(panel,"rowsReset","Reset track height",[height]{height(0);});
    panel->addSeparator();
    panel->addAction(w.autoCrossfadeAction);
    auto* fades=panel->addAction("Show fade controls");
    fades->setObjectName("showFades");fades->setCheckable(true);fades->setChecked(showFades);
    fades->setShortcut(QKeySequence("Shift+F"));addAction(fades);
    connect(fades,&QAction::triggered,this,[this](bool value){
        if(audioDrag)cancel();
        showFades=value;unsetCursor();update();
    });
    connect(panel,&QMenu::aboutToShow,this,[=,this]{
        touchMode(panel,w.prefs.touch);
        in->setEnabled(page.length>16*Step);out->setEnabled(page.length<page.limit);
        taller->setEnabled(rowZoom<6);shorter->setEnabled(rowZoom>-2);
    });
}
void Roll::installViewMenu(){
    viewKey=new ViewKey(this,"pianoView","Piano roll view · Time zoom, note height and expression");
    auto* panel=viewKey->menu();
    auto zoom=[this](bool in){
        if(gesture())return;
        customZoom=true;
        const int width=gridRect().width();
        page.zoom(width/2,width,in);
        pan(page.first);
    };
    auto* in=entry(panel,"timeIn","Zoom in time",[zoom]{zoom(true);});
    auto* out=entry(panel,"timeOut","Zoom out time",[zoom]{zoom(false);});
    entry(panel,"timeFit","Fit source",[this]{fitSource();});
    panel->addSeparator();
    auto height=[this](int n){
        if(gesture())return;
        const int next=std::clamp(n,8,48);
        for(auto& low:bases)
            low=std::clamp(low+rows/2-next/2,LowestKey,HighestKey+1-next);
        rows=next;update();
    };
    auto* taller=entry(panel,"rowsTaller","Taller notes",[this,height]{height(rows-4);});
    auto* shorter=entry(panel,"rowsShorter","Shorter notes",[this,height]{height(rows+4);});
    entry(panel,"rowsReset","Reset note height",[this,height]{height(w.prefs.touch?16:25);});
    panel->addSeparator();
    auto* names=entry(panel,"drumNames","Show instrument note names",[this]{setProperty("hideDrumNoteNames",drumNamesVisible(*this));update();});
    names->setCheckable(true);
    auto* lanes=new QActionGroup(panel);
    auto choose=[this,panel,lanes](const char* id,const char* label,NoteLane item){
        auto* a=entry(panel,id,label,[this,item]{lane=item;velocityLane=true;update();});
        a->setCheckable(true);lanes->addAction(a);return a;
    };
    auto* vel=choose("laneVelocity","Velocity",NoteLane::Velocity);
    auto* pan=choose("lanePan","Pan",NoteLane::Pan);
    auto* fine=choose("laneFine","Fine pitch",NoteLane::Fine);
    auto* expand=entry(panel,"laneHeight","Large lane",[this]{tallLane=!tallLane;velocityLane=true;update();});
    expand->setCheckable(true);
    auto* fold=entry(panel,"laneToggle","Hide lane",[this]{velocityLane=!velocityLane;update();});
    connect(panel,&QMenu::aboutToShow,this,[=,this]{
        touchMode(panel,w.prefs.touch);
        in->setEnabled(page.length>16*Step);out->setEnabled(page.length<page.limit-passage().origin);
        taller->setEnabled(rows>8);shorter->setEnabled(rows<48);
        const bool mapped=hasForgeMap(w.song.tracks[w.track].ay);
        names->setEnabled(mapped);names->setVisible(mapped);
        names->setChecked(mapped && drumNamesVisible(*this));
        const auto caps=slideCapabilities(w.song,w.track);
        // A drum map has no per-note pan/fine lanes. Reuse those rows rather
        // than growing the touch menu or squeezing its tap targets.
        pan->setVisible(!mapped || caps.pan);fine->setVisible(!mapped || caps.fine);
        pan->setEnabled(caps.pan);fine->setEnabled(caps.fine);
        vel->setChecked(lane==NoteLane::Velocity);
        pan->setChecked(lane==NoteLane::Pan);fine->setChecked(lane==NoteLane::Fine);
        expand->setChecked(tallLane);
        fold->setText(velocityLane?"Hide lane":"Show lane");
    });
    syncView();
}
void Roll::syncView(){
    const auto caps=slideCapabilities(w.song,w.track);
    if((lane==NoteLane::Pan && !caps.pan)||(lane==NoteLane::Fine && !caps.fine))
        lane=NoteLane::Velocity;
    const auto size=w.prefs.touch?44:27;
    viewKey->setFixedSize(size,size);viewKey->move(w.prefs.touch?44:32,2);
}
QString Roll::laneTitle(bool compact) const{
    switch(lane){
    case NoteLane::Pan:return "Pan";
    case NoteLane::Fine:return compact?"Cents":"Fine pitch";
    default:return compact?"Vel.":"Velocity";
    }
}
QString Roll::laneText(const Note& n) const{
    switch(lane){
    case NoteLane::Pan:
        return !n.pan?"Centre":QString("%1 %2%").arg(n.pan<0?"L":"R").arg(std::abs(n.pan));
    case NoteLane::Fine:return (n.fine>0?"+":"")+QString::number(n.fine)+" ct";
    default:return QString::number(n.velocity);
    }
}
int Roll::laneY(const Note& n) const{
    const int span=std::max(1,height()-gridRect().bottom()-16);
    const int zero=height()-5-span/2;
    switch(lane){
    case NoteLane::Pan:return zero-int(std::lround((span/2)*n.pan/100.));
    case NoteLane::Fine:return zero-int(std::lround((span/2)*n.fine/1200.));
    default:return height()-5-span*n.velocity/127;
    }
}
void Roll::editLane(Note& n,QPoint pos,Qt::KeyboardModifiers mods){
    const int span=std::max(2,height()-gridRect().bottom()-16);
    const int above=height()-5-pos.y();
    const int fromZero=above-span/2;
    auto bipolar=[&](int limit,int start){
        const int exact=start+drag->press.y()-pos.y();
        const int wide=std::abs(fromZero)<=1?0:int(std::lround(double(fromZero)*limit/(span/2)));
        return std::clamp(mods.testFlag(Qt::ShiftModifier)?exact:wide,-limit,limit);
    };
    switch(lane){
    case NoteLane::Pan:n.pan=bipolar(100,drag->anchor.pan);break;
    case NoteLane::Fine:n.fine=bipolar(1200,drag->anchor.fine);break;
    default:n.velocity=std::clamp(int(std::lround(above*127./span)),n.slideNote?0:1,127);break;
    }
}
}
