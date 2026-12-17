// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "curve_view.hpp"
#include "../project_assets.hpp"
#include "audio_clip_view.hpp"
#include "audio_editor.hpp"
#include "ay_host.hpp"
#include "channels.hpp"
#include "control_lane.hpp"
#include "browser.hpp"
#include "project_browser.hpp"
#include "catalog_view.hpp"
#include <QDragEnterEvent>
#include <QMimeData>
#include <QFileInfo>
#include <QUrl>
#include <QMessageBox>
#include <QPushButton>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QApplication>
#include <QWheelEvent>
#include <QPainterPath>
#include <QListView>
#include <QInputDialog>
#include <QToolTip>
#include <QHelpEvent>
#include <QPaintEvent>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
QColor paintFor(int track){
    return track<0?amber:trackColor[track%(std::size(trackColor)-1)];
}
int ownerRow(const Automation& clip){
    if(clip.lane>=0)return clip.lane;
    const auto& target=clip.target;
    return !target.key.orphan && target.key.kind==OwnerKind::Track ? target.key.bus() : target.owner-1;
}
QString parameter(Target t){
    if(t==Tempo)return "Tempo";
    if(t.param==Param::Gain)return "Gain";
    if(t.param==Param::Mute)return "Mute";
    return QString::fromWCharArray(describe(t)->name);
}
QString caption(const Window& w,Target t,int lane){
    if(bound(t))return boundCaption(w.song,t,lane);
    if(!t.owner || t.owner==lane+1)return parameter(t);
    return w.trackTitle(t.owner-1)+" · "+parameter(t);
}
// Even a half-bar clip should say which knob it moves, not repeat the
// same truncated device name on every row. The full binding remains in
// the tooltip, the point editor and any row wide enough to show it.
QString fitCaption(const Window& w,Target t,int lane,int width,int size,bool heading=false){
    const QFontMetrics font(type(size,true));
    const auto full=caption(w,t,lane);
    if(!bound(t) || font.horizontalAdvance(full)<=width)
        return font.elidedText(full,Qt::ElideRight,width);
    auto* clip=w.song.find(t);
    if(!clip)return font.elidedText(full,Qt::ElideRight,width);
    auto name=QString::fromStdString(clip->info.name);
    const auto& key=t.key;
    if(key.device==DeviceKind::Insert){
        if(key.parameter==uint32_t(devices::Native::Mix))name="Mix";
        const auto numbered=name+" #"+QString::number(key.instance);
        if(heading || font.horizontalAdvance(numbered)<=width)name=numbered;
    }
    if(heading && key.orphan)name="Missing · "+name;
    return font.elidedText(name,Qt::ElideRight,width);
}
QString format(const Song& song,Target t,int value){
    if(bound(t)){
        if(auto* clip=song.find(t))return boundValue(clip->info,value);
        return "Unavailable";
    }
    if(t.param==Param::Mute)return value?"Muted":"On";
    return QString::number(value)+(t==Tempo?" BPM":t.param==Param::Cutoff?" Hz":"%");
}
QString timeAt(const Song& s,int tick){
    const auto p=s.meter.position(tick);
    return QString("%1:%2:%3").arg(p.bar).arg(p.beat).arg(p.part);
}
int braceHeight(const Window& w){return w.prefs.touch?20:13;}
int grip(const Window& w){return w.prefs.touch?18:8;}
int titleHeight(const Window& w){return w.prefs.touch?23:18;}
// The displayed brace and its hit target must agree. Keep the middle of
// even a short selection draggable on a narrow window.
int handle(const Window& w,int x,int first,int end){
    const int radius=std::min(grip(w),std::max(1,(end-first)/3));
    if(x>=first-grip(w) && x<first+radius)return -1;
    if(x>=end-radius && x<end+grip(w))return 1;
    return 0;
}
class InstrumentKey final : public QPushButton {
    KeyFocus keyboard;
public:
    explicit InstrumentKey(QWidget* owner):QPushButton(owner){setFocusPolicy(Qt::TabFocus);}
    bool event(QEvent* e) override{
        // Space operates a keyboard-focused key, not the global transport.
        // Clicking the key should not steal the transport shortcut afterwards.
        keyboard.observe(e);
        const auto kind=e->type();
        if((kind==QEvent::ShortcutOverride || kind==QEvent::KeyPress || kind==QEvent::KeyRelease) &&
           isEnabled() && keyboard.visible(this)){
            auto* key=static_cast<QKeyEvent*>(e);
            const auto code=key->key();
            if(!(key->modifiers() & ~Qt::KeypadModifier) &&
               (code==Qt::Key_Space || code==Qt::Key_Return || code==Qt::Key_Enter)){
                e->accept();
                if(kind==QEvent::ShortcutOverride || key->isAutoRepeat())return true;
                if(code!=Qt::Key_Space){if(kind==QEvent::KeyPress)click();return true;}
            }
        }
        return QPushButton::event(e);
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        drawKeycap(p,rect(),isDown(),false,isEnabled() && underMouse(),keyboard.visible(this));
        const int size=std::min({width()-6,height()-6,height()>=44?23:20});
        glyph(p,G::Add,QRectF((width()-size)*.5,(height()-size)*.5+isDown(),size,size),
              !isEnabled()?low:isDown()?amber:ink);
    }
};
int curveX(QRect area,int x){
    const int radius=std::min(5,std::max(0,(area.width()-1)/2));
    return std::clamp(x,area.left()+radius,area.right()-radius);
}
int curveY(const Window& w,QRect area,Target t,int value){
    const int top=area.top()+titleHeight(w)+5,bottom=area.bottom()-6;
    const auto* d=describe(t);
    return bottom-int(std::lround((bottom-top)*double(value-d->min)/(d->max-d->min)));
}
}

void cursorLine(QPainter& p,QRect area,int first,int length,int tick){
    if(tick<first||tick>first+length)return;
    const int x=std::min(area.right(),area.x()+int(int64_t(tick-first)*area.width()/length));
    line(p,x,area.top(),x,area.bottom(),amber);
    p.setBrush(amber);p.setPen(Qt::NoPen);
    int y=area.y();
    p.drawPolygon(QPolygon{{x-5,y},{x+5,y},{x+5,y+5},{x,y+10},{x-5,y+5}});
}
Arrangement::Arrangement(Window& owner):TimelinePane(owner){
    addTrack=new InstrumentKey(this);
    addTrack->setObjectName("addTrack");
    addTrack->setAccessibleName("Add instrument track");
    addTrack->setToolTip("Add instrument track   Ctrl+Shift+T");
    addTrack->setAccessibleDescription("Choose a sound to create a track. Cancel to leave the playlist unchanged.");
    connect(addTrack,&QPushButton::clicked,this,[this]{w.addInstrument();});
    addCurve=new Button(G::Automation,"Create automation clip",true);
    addCurve->setParent(this);
    addCurve->setObjectName("addAutomationClip");
    connect(addCurve,&QToolButton::clicked,this,[this]{chooseAutomation(w.track);});
    selectClips=new Button(G::Select,"Select clips · Drag a box · Ctrl-click toggles · Shift adds",true);
    selectClips->setObjectName("selectClips");
    selectClips->setParent(this);
    selectClips->setCheckable(true);
    connect(selectClips,&QToolButton::clicked,this,[this]{
        cancel();setFocus();
        w.status->setText("Drag a box to select. Drag a selected clip to move the group. Ctrl-click toggles.");
    });
    installViewMenu();
    scroll=new QScrollBar(Qt::Vertical,this);
    scroll->hide();bindTimeline();
    connect(scroll,&QScrollBar::valueChanged,this,[this]{dropRow=-1;update();});
    connect(w.library,&QAbstractItemModel::modelAboutToBeReset,this,[this]{
        if(dropEntry>=0){dropEntry=dropRow=-1;w.browser->catalog->previewDrop(false);update();}
    });
    // Pan at the UI clock rate, not at the rate of mouse-move events. A
    // stationary pointer near the edge should be enough to reach track 16.
    connect(&w.pulse,&QTimer::timeout,this,[this]{
        if(!curve || curve->kind!=CurveDrag::Move || !curve->moved ||
           !isVisible() || !scroll->isVisible())return;
        const int edge=std::max(15,lineHeight()/4);
        const int direction=press.y()<head()+edge?-1:press.y()>=height()-edge?1:0;
        if(!direction)return;
        const int before=scroll->value();
        scroll->setValue(before+direction*std::max(1,lineHeight()/6));
        if(before!=scroll->value())updateDraft(press,{});
    });
    setMinimumWidth(350);
}
int Arrangement::left() const{return w.prefs.touch?200:width()<820?148:176;}
int Arrangement::head() const{return w.prefs.touch?54:42;}
int Arrangement::lineHeight() const{return (w.prefs.touch?92:72)+rowZoom*12;}
int Arrangement::span() const{return std::max(1,width()-left()-(scroll->isHidden()?0:scroll->width()));}
int Arrangement::xAt(int tick) const{return left()+page.pixel(tick,span());}
int Arrangement::tickAt(int x,int unit)const{
    return page.tick(x-left(),span(),unit);
}
int Arrangement::rowAt(int y) const{
    if(y<head() || y>=bottom())return -1;
    const int row=(y-head()+scroll->value())/lineHeight();
    return row<int(rows.size())?row:-1;
}
int Arrangement::rowFor(int track,std::optional<Target> target) const{
    for(int i=0;i<int(rows.size());++i)if(rows[i].track==track && rows[i].target==target)return i;
    return -1;
}
QRect Arrangement::band(int row) const{
    return row<0?QRect{}:QRect(0,head()+row*lineHeight()-scroll->value(),left()+span(),lineHeight());
}
QRect Arrangement::muteRect(int row) const {
    int size=w.prefs.touch?42:27;
    return {left()-size-7,band(row).center().y()-size/2,size,size};
}
QRect Arrangement::cell(int track,int slot) const {
    auto items=w.song.tracks[track].placements;
    if(block && block->track==track && block->moved)items[block->slot]=block->draft;
    int first=items[slot].start(slot),end=first+items[slot].length;
    if(slot && items[0].start(0)==0 && first==ClipTicks)first=std::max(first,items[0].length);
    const auto r=band(rowFor(track));
    if(r.isEmpty())return {};
    return {xAt(first),r.top(),std::max(0,xAt(end)-xAt(first)),r.height()};
}
QRect Arrangement::automationRect(int id) const{
    auto* a=w.song.clipById(id);if(!a)return {};
    auto r=band(rowFor(ownerRow(*a),a->target));
    if(r.isEmpty())return {};
    return {xAt(a->first),r.top()+1,xAt(a->end)-xAt(a->first),r.height()-3};
}
QPoint Arrangement::automationPoint(int id,const Key& key) const{
    const auto* a=w.song.clipById(id);if(!a)return {};
    const auto r=automationRect(id);
    return {curveX(r,xAt(key.tick)),curveY(w,r,a->target,key.value)};
}
void Arrangement::sync(){
    if(dropEntry>=0)w.browser->catalog->previewDrop(false);
    dropRow=dropEntry=-1;
    rows.clear();
    auto addRows=[&](int lane){
        if(lane>=0)rows.push_back({lane,{}});
        for(const auto& clip:w.song.automation){
            if(ownerRow(clip)==lane && rowFor(lane,clip.target)<0)rows.push_back({lane,clip.target});
        }
    };
    addRows(-1); // unassigned song automation, e.g. a legacy tempo map
    for(int i=0;i<int(w.song.tracks.size());++i)if(w.song.tracks[i].active)addRows(i);
    if(selectedId && !w.song.clipById(selectedId))selectedId=0;
    std::erase_if(clips,[&](const auto& c){
        const auto& tr=w.song.tracks[c.track];
        return !tr.active || c.audio!=tr.isAudio() || tr.clips[c.audio?0:c.index].id!=c.id ||
            (c.audio?c.index>=tr.audioCount():tr.clips[c.index].notes.empty());
    });
    const int h=head(),size=w.prefs.touch?44:32;
    const int inset=std::min(12,(left()-4*size-12)/2);
    addTrack->setFixedSize(size,size);addTrack->move(inset,(h-size)/2);
    addTrack->setEnabled(w.freeTrack()>=0);
    addTrack->setToolTip(addTrack->isEnabled()?"Add instrument track   Ctrl+Shift+T":
        QString("All %1 instrument tracks are in use.").arg(w.song.tracks.size()));
    addCurve->setFixedSize(size,size);addCurve->move(inset+size+4,(h-size)/2);
    selectClips->setFixedSize(size,size);selectClips->move(inset+2*(size+4),(h-size)/2);
    viewKey->setFixedSize(size,size);viewKey->move(left()-size-inset,(h-size)/2);
    const int available=std::max(1,bottom()-h);
    scroll->setGeometry(width()-12,h,12,available);
    // Leave room to drop below the last channel even in a long project.
    const int extent=int(rows.size())+(w.freeTrack()>=0?1:0);
    scroll->setRange(0,std::max(0,extent*lineHeight()-available));
    scroll->setSingleStep(lineHeight());scroll->setPageStep(available);
    scroll->setVisible(scroll->maximum()>0);
    syncTimeline();
    update();
}
void Arrangement::resizeEvent(QResizeEvent*){sync();}
void Arrangement::reveal(int track,int id){
    selectedId=id;
    if(id)clips.clear();
    const auto* clip=w.song.clipById(id);
    int row=clip?rowFor(ownerRow(*clip),clip->target):rowFor(track);
    if(row<0)return;
    if(clip && (clip->end<=page.first || clip->first>=page.end()))ensureTime(clip->first);
    auto r=band(row);
    if(row==int(rows.size())-1 && w.freeTrack()>=0 && bottom()-head()>=2*lineHeight())
        r.setBottom(r.bottom()+lineHeight());
    if(r.top()<head())scroll->setValue(scroll->value()+r.top()-head());
    else if(r.bottom()>=bottom())scroll->setValue(scroll->value()+r.bottom()-bottom()+1);
    update();
}
void Arrangement::cancel(){
    cancelHand();
    if(dropEntry>=0)w.browser->catalog->previewDrop(false);
    dropRow=dropEntry=-1;
    if(audioDrag || (curve && (curve->kind==CurveDrag::Point || curve->kind==CurveDrag::Bend)))QToolTip::hideText();
    scrub=false;clipBox.reset();groupMove.reset();
    range.reset();curve.reset();block.reset();audioDrag.reset();unsetCursor();update();
}
void Arrangement::drawRuler(QPainter& p){
    const int y=braceHeight(w);
    p.fillRect(0,0,left()-1,head()-1,deck);
    p.fillRect(left(),0,span(),y,floorInk);
    p.save();p.setClipRect(left(),0,span(),head());
    ruler(p,QRect(left(),y,span(),head()-y-1),page.first,page.length,w.song.meter);
    const auto cycle=range?range->draft:w.song.loopRange();
    const auto shade=range || w.sound.looping()?amber:low;
    int a=xAt(cycle.first),b=xAt(cycle.end);
    if(b>a && (range || w.sound.looping() || w.song.cycle!=Cycle{})){
        const int edge=std::min((b-a)/2,y-2);
        p.fillRect(a,1,b-a,y-2,shade.darker(250));
        p.fillRect(a,1,b-a,2,shade);
        p.setPen(Qt::NoPen);p.setBrush(shade);
        p.drawPolygon(QPolygon{{a,1},{a+edge,1},{a,y-1}});
        p.drawPolygon(QPolygon{{b-1,1},{b-edge-1,1},{b-1,y-1}});
    }
    if(range && range->moved){
        auto label=timeAt(w.song,cycle.first)+"  →  "+timeAt(w.song,cycle.end);
        int width=QFontMetrics(type(11,true,true)).horizontalAdvance(label)+16;
        QRect box(std::clamp((a+b-width)/2,left(),std::max(left(),left()+span()-width)),y,width,head()-y-1);
        p.fillRect(box,slab);text(p,box,label,amber,11,true,Qt::AlignCenter,true);
    }
    p.restore();
}
void Arrangement::drawClip(QPainter& p,const Track& tr,int t,int slot) {
    auto r=cell(t,slot).adjusted(0,1,-1,-2);
    const auto visible=r.intersected(QRect(left(),r.y(),span(),r.height()));
    if(visible.isEmpty())return;
    const bool active=t==w.track && slot==w.slot && !selectedId;
    const auto& drag=w.roll->drag;
    const auto& clip=drag && drag->track==t && drag->slot==slot?drag->draft:tr.clips[slot];
    if(clip.notes.empty()){
        // No pattern exists yet. Indicate where the next piano-roll edit
        // will land without drawing a fake clip, title, or persistent hint.
        if(active && r.width()>6){
            auto shade=paintFor(t);shade.setAlpha(96);
            p.save();p.setClipRect(visible,Qt::IntersectClip);p.setBrush(Qt::NoBrush);p.setPen(QPen(shade,1,Qt::DashLine));
            p.drawRect(r.adjusted(2,2,-2,-2));p.restore();
        }
        return;
    }
    const auto title=titleHeight(w);
    const auto& placement=tr.placements[slot];
    const auto muted=w.song.value({Param::Mute,t+1},w.tick());
    const bool invalid=block && block->track==t && block->slot==slot && !block->allowed;
    const auto body=invalid?red:muted?QColor("#94999e"):paintFor(t);
    p.save();p.setClipRect(visible,Qt::IntersectClip);
    p.fillRect(r,body);
    p.fillRect(r.x(),r.y(),r.width(),title,active?floorInk:body.darker(112));
    const auto label=w.trackTitle(t)+(slot?" B":" A");
    // Clip colours belong to the arrangement, not to the chassis finish.
    const QColor titleInk=active?(deck.lightness()>127?ink:body):QColor("#101317");
    text(p,visible.adjusted(6,0,-10,title-r.height()),label,titleInk,11,true);
    const auto base=tr.start(slot);
    const int firstEdge=base+std::max(1,(page.first-base)/placement.source+1)*placement.source;
    const auto period=double(placement.source)*span()/page.length;
    if(period>=7)for(int tick=firstEdge;tick<std::min(page.end(),tr.end(slot));tick+=placement.source){
        int edge=xAt(tick);if(edge<=r.x())continue;
        p.setPen(QPen(body.darker(160),1,Qt::DashLine));p.drawLine(edge,r.y()+title,edge,r.bottom());
        p.setBrush(titleInk);p.setPen(Qt::NoPen);
        p.drawPolygon(QPolygon{{edge-3,r.y()},{edge+3,r.y()},{edge,r.y()+5}});
    }
    int lo=HighestKey+1,hi=LowestKey-1;
    for(const auto& n:clip.notes)if(n.tick<placement.source){
        lo=std::min(lo,n.pitch);hi=std::max(hi,n.pitch);
    }
    auto noteY=[&](int pitch){return r.bottom()-6-(pitch-lo)*(r.height()-title-11)/std::max(1,hi-lo);};
    if(period<1.){
        // Below one pixel per repeat, each source pitch occupies every
        // column. Paint it once instead of expanding thousands of repeats.
        for(const auto& n:clip.notes)if(n.tick<placement.source)
            p.fillRect(visible.left(),noteY(n.pitch),visible.width(),3,QColor("#101317"));
    }else forEachClipNote(tr,slot,clip,[&](const Note& n,int tick,int length){
        p.fillRect(xAt(tick)+1,noteY(n.pitch),std::max(1,xAt(tick+length)-xAt(tick)-2),3,QColor("#101317"));
    },page.first,page.end());
    if(active){
        p.setPen(body);p.setBrush(Qt::NoBrush);p.drawRect(r.adjusted(0,0,-1,-1));
        for(auto offset:{4,7})line(p,r.right()-offset,r.y()+4,r.right()-offset,r.y()+title-4,body);
    }
    p.restore();
}
void Arrangement::drawAutomation(QPainter& p,const Automation& a,QRect box){
    const auto visible=box.intersected(QRect(left(),box.top(),span(),box.height()));
    if(visible.isEmpty())return;
    const bool selected=a.id==selectedId;
    const QColor color=curve && curve->draft.id==a.id && !curve->allowed?red:a.target.key.orphan?low:paintFor(ownerRow(a));
    const int title=titleHeight(w);
    p.save();p.setClipRect(visible,Qt::IntersectClip);
    p.fillRect(box,floorInk);
    const QColor header=selected?color:color.darker(245);
    const QColor titleInk=qGray(header.rgb())>127?QColor("#101317"):QColor("#fafbfc");
    p.fillRect(box.left(),box.top(),box.width(),title,header);
    const auto textBox=visible.adjusted(6,0,-6,title-box.height());
    if(textBox.width()>0){
        const auto label=fitCaption(w,a.target,ownerRow(a),textBox.width(),11);
        text(p,textBox,label,titleInk,11,true);
    }
    const auto handle=selected?titleInk:color;
    if(box.width()>35)for(int x:{box.left()+2,box.right()-2})
        line(p,x,box.top()+4,x,box.top()+title-4,handle);
    p.setRenderHint(QPainter::Antialiasing);
    auto pointFor=[&](const Key& k){return QPointF(curveX(box,xAt(k.tick)),curveY(w,box,a.target,k.value));};
    curves::draw(p,a,pointFor,color,box.bottom(),w.prefs.touch);
    p.restore();
}
void Arrangement::paintEvent(QPaintEvent* event){
    QPainter p(this);p.fillRect(rect(),seam);
    p.save();p.setClipRect(0,head(),left()+span(),std::max(0,bottom()-head()));
    const auto cycle=range?range->draft:w.song.loopRange();
    struct GridMark {int x,shadeTo;bool bar;};
    std::vector<GridMark> guides;
    const auto& meter=w.song.meter;
    const double pixel=double(span())/page.length;
    eachGridMark(meter,page.first,page.length,span(),[&](int tick,const Signature& sig,int stop){
        auto pos=meter.position(tick);
        if(pos.part)return;
        const bool strong=pos.beat==1;
        const int last=strong && pos.bar%2==0 && sig.barTicks()*pixel>=7
            ?std::min(stop,tick+sig.barTicks()):tick;
        guides.push_back({xAt(tick),xAt(last),strong});
    });
    const auto pos=meter.position(page.first);
    const auto& meterAtLeft=meter.at(page.first);
    int leftShade=0;
    if((pos.beat!=1 || pos.part) && pos.bar%2==0 && meterAtLeft.barTicks()*pixel>=7){
        const int end=meter.tick({pos.bar+1,1,0});
        leftShade=xAt(end<0?page.end():std::min(end,page.end()))-left();
    }
    const int count=(bottom()-head()+scroll->value())/lineHeight()+1;
    // The vacant drop area is one continuous timeline, not a stack of
    // empty-looking tracks. Only real rows have headers and separators.
    for(int i=scroll->value()/lineHeight();i<count;++i){
        auto r=band(i);
        const bool real=i<int(rows.size());
        if(!real)r.setBottom(bottom());
        const int t=real?rows[i].track:-1;
        const auto target=real?rows[i].target:std::optional<Target>{};
        if(real && !event->rect().intersects(r))continue;
        const auto body=t==w.track&&!target?slab:deck;
        p.fillRect(0,r.top(),left()-1,r.height()-1,body);
        p.fillRect(left(),r.top(),span(),r.height()-1,bed);
        p.save();p.setClipRect(QRect(left(),r.top(),span(),r.height()-1),Qt::IntersectClip);
        if(leftShade>0)p.fillRect(left(),r.top(),leftShade,r.height()-1,deck);
        for(auto g:guides){
            if(g.shadeTo>g.x)p.fillRect(g.x,r.top(),g.shadeTo-g.x,r.height()-1,deck);
            line(p,g.x,r.top(),g.x,r.bottom()-1,g.bar?grid:slab);
        }
        if((w.sound.looping() || range) && (range || w.song.cycle!=Cycle{})){
            auto tint=amber;tint.setAlpha(15);
            p.fillRect(xAt(cycle.first),r.top(),xAt(cycle.end)-xAt(cycle.first),r.height()-1,tint);
        }
        p.restore();
        if(!real)break;
        if(target){
            auto color=target->key.orphan?low:paintFor(t);
            p.fillRect(7,r.top(),2,r.height()-1,color);
            auto heading=fitCaption(w,*target,t,left()-31,12,true);
            text(p,QRect(18,r.y()+5,left()-24,r.height()/2),heading,ink,12,true);
            text(p,QRect(18,r.center().y()-4,left()-24,r.height()/2),format(w.song,*target,w.song.value(*target,w.tick())),deck.lightness()>127?dim:color,11);
            for(const auto& clip:w.song.automation)if(ownerRow(clip)==t && clip.target==*target){
                if(curve && curve->original.id==clip.id)continue;
                drawAutomation(p,clip,automationRect(clip.id));
            }
        }else{
            const bool missing=w.missingTrack(t);
            const auto alert=deck.lightness()>127?QColor("#b1212c"):red;
            if(missing){
                auto wash=alert;wash.setAlpha(38);
                p.fillRect(0,r.top(),left()-1,r.height()-1,wash);
            }
            p.fillRect(0,r.top(),3,r.height()-1,missing?alert:paintFor(t));
            auto mute=muteRect(i);
            const auto name=QFontMetrics(type(13,true)).elidedText(w.trackTitle(t),Qt::ElideRight,mute.left()-18);
            const auto& source=w.song.rack.instruments[t];
            const bool showPort=source.midiPort && r.height()>=42;
            text(p,QRect(12,r.top()-(showPort?8:0),mute.left()-16,r.height()),name,missing?alert:ink,13,true);
            if(showPort)text(p,QRect(12,r.center().y()+2,mute.left()-16,18),
                source.enabled?QString("Port %1").arg(source.midiPort):QString("Port %1 · Off").arg(source.midiPort),
                source.enabled?(deck.lightness()>127?dim:paintFor(t)):low,11);
            const bool muted=w.song.value({Param::Mute,t+1},w.tick());
            p.fillRect(mute,muted?amber:floorInk);
            text(p,mute,"M",muted?palette().highlightedText().color():dim,11,true,Qt::AlignCenter);
            if(w.song.find({Param::Mute,t+1}))p.fillRect(mute.x(),mute.bottom()-1,mute.width(),2,amber);
            const auto& tr=w.song.tracks[t];
            if(tr.emptyAudio)continue;
            if(tr.sample.region)drawAudio(p,t);
            else if(block && block->track==t && block->moved){
                auto draft=tr;
                draft.placements[block->slot]=block->draft;
                for(int s=0;s<int(tr.clips.size());++s)drawClip(p,draft,t,s);
            }else for(int s=0;s<int(tr.clips.size());++s)drawClip(p,tr,t,s);
        }
    }
    if(curve){
        const auto& a=curve->draft;
        int row=rowFor(ownerRow(a),a.target);
        if(row<0)row=rowFor(ownerRow(a));
        const auto r=band(row);
        drawAutomation(p,a,{xAt(a.first),r.top()+1,xAt(a.end)-xAt(a.first),lineHeight()-3});
    }
    if(dropRow>=0){
        const bool fresh=dropRow==int(rows.size());
        const int t=fresh?w.freeTrack():rows[dropRow].track;
        const auto color=paintFor(t);
        const auto area=band(dropRow).adjusted(0,0,-1,-1);
        auto shade=color;shade.setAlpha(fresh?36:20);
        p.fillRect(area,shade);
        p.setPen(QPen(color,1));p.setBrush(Qt::NoBrush);
        p.drawRect(area.adjusted(0,0,-1,-1));
        p.fillRect(0,area.top(),3,area.height(),color);
        // Name the destination before release without covering its notes.
        if(fresh){
            glyph(p,G::Add,QRectF(12,area.center().y()-9,18,18),color);
            text(p,QRect(left(),area.y(),span(),area.height()),"Drop to create a track",
                 color,w.prefs.touch?14:13,true,Qt::AlignCenter);
        }else{
            const QRect label(4,area.top()+1,left()-5,area.height()-2);
            p.fillRect(label,slab);
            const int size=w.prefs.touch?13:12;
            const auto caption=QFontMetrics(type(size,true)).elidedText((w.browser->project->dragging()?"Place · ":"Replace · ")+w.trackTitle(t),Qt::ElideRight,label.width()-16);
            text(p,label.adjusted(8,0,-8,0),caption,color,size,true,Qt::AlignLeft|Qt::AlignVCenter);
        }
    }
    drawSelection(p);
    p.restore();
    drawRuler(p);
    cursorLine(p,QRect(left(),braceHeight(w),span(),bottom()-braceHeight(w)),page.first,page.length,w.tick());
}

void Arrangement::editCycle(Cycle cycle){
    if(cycle!=Cycle{} && !cycle.valid())return;
    if(cycle!=w.song.cycle || !w.song.loopEnabled())
        w.edit([&]{w.song.cycle=cycle;w.song.setLoopEnabled(true);});
    w.sound.loop(w.song.loopEnabled());w.loop->setChecked(w.sound.looping());
    w.seek(cycle.first);
}
void Arrangement::chooseAutomation(int t,int first){
    if(t<0 || t>=int(w.song.tracks.size()) || !w.song.tracks[t].active)t=-1;
    QMenu menu(this);
    auto add=[&](Target target){
        auto* action=menu.addAction(parameter(target),this,[this,t,first,target]{
            w.placeAutomation(target,t,first);
        });
        action->setObjectName("createCurve"+QString::number(int(target.param)));
    };
    add(Tempo);
    if(t>=0){
        menu.addSeparator();
        if(!w.song.rack.instruments[t].midiPort)add({Param::Gain,t+1});
        add({Param::Mute,t+1});
        if(w.song.rack.instruments[t].kinu){
            menu.addSeparator();
            for(auto param:KinuParams)add({param,t+1});
        }
    }
    menu.exec(addCurve->mapToGlobal(QPoint(0,addCurve->height())));
}
void Arrangement::trackMenu(int t,int first,QPoint screen){
    QMenu menu(this);
    menu.addAction("Add instrument track…",this,[this]{w.addInstrument();})->setEnabled(w.freeTrack()>=0);
    if(t>=0 && w.missingTrack(t))menu.addAction("Missing files and plug-ins…",this,[this]{w.showMissingAssets();});
    const int lane=t>=0 && first>=0 && w.song.tracks[t].isAudio()?t:-1;
    menu.addAction(lane>=0?"Add audio clip here…":"Add audio clip…",this,[this,first,lane]{
        importAudio(w,first<0?w.tick():first,{},lane);
    })->setEnabled(lane>=0 || w.freeTrack()>=0);
    if(t>=0){
        int hit=first<0?-1:slotAt(t,xAt(first));
        int s=hit>=0?hit:w.slot;
        if(w.song.tracks[t].sample.region)audioMenu(menu,t,mapFromGlobal(screen));
        else if(!w.song.tracks[t].emptyAudio)menu.addAction("Piano roll",this,[this,t,first,s]{
            w.select(t,s);w.changeView(View::Piano,first);
        });
        if(!w.song.tracks[t].clips[s].notes.empty()){
            const QString part=s?" B":" A";
            menu.addAction("Move"+part+" to bar…",this,[this,t,s]{adjustSpan(t,s,SpanEdit::Move);})
                ->setObjectName("movePattern");
            const auto& p=w.song.tracks[t].placements[s];
            if(canRepeatVisible(t,s)){
                menu.addAction("Repeat visible"+part+" ("+periodName(t,s,p.length)+") through bar…",
                    this,[this,t,s]{adjustSpan(t,s,SpanEdit::RepeatVisible);})
                    ->setObjectName("repeatVisiblePattern");
            }
            const auto verb=p.length<p.source?"Reveal, then repeat":"Repeat";
            menu.addAction(verb+part+" source ("+periodName(t,s,p.source)+") through bar…",
                this,[this,t,s]{adjustSpan(t,s,SpanEdit::Extend);})
                ->setObjectName("repeatPattern");
            menu.addAction("Loop"+part,this,[this,t,s]{
                const auto& tr=w.song.tracks[t];
                editCycle({tr.visibleStart(s),tr.end(s)});
            })->setObjectName("loopPattern");
            if(hit>=0)menu.addAction("Remove from Arrangement",this,[this,t,s]{
                w.edit([&]{
                    if(!assets::detachPattern(w.song,t,s))
                        w.status->setText("Project is full. Remove unused patterns in Project first.");
                });
            })->setObjectName("removePatternPlacement");
        }
        // A newly assigned WAV is still a sampler and must not silently
        // change its original notes. Offer one explicit full-length trigger
        // on an empty part, including tempo changes before and inside it.
        const auto& channel=w.song.tracks[t];
        if(channel.sample.data && !channel.sample.region && !channel.external.binding && !w.song.rack.instruments[t].enabled &&
           channel.clips[s].notes.empty() && channel.visibleStart(s)==channel.start(s)){
            auto* place=menu.addAction(s?"Place WAV at original pitch in B":"Place WAV at original pitch in A",this,[this,t,s]{
                auto& row=w.song.tracks[t];
                if(!row.active || !row.sample.data || row.external.binding || w.song.rack.instruments[t].enabled ||
                   !row.clips[s].notes.empty() || row.visibleStart(s)!=row.start(s))return;
                const auto& source=*row.sample.data;
                const auto& placement=row.placements[s];
                const int start=row.start(s),limit=std::min(placement.length,placement.source);
                const auto time=timeline(w.song,Rate,start+limit);
                const auto enough=[&](int length){
                    const auto frames=time.frame(start+length)-time.frame(start);
                    return std::int64_t(frames)*source.rate>=std::int64_t(row.sample.frames())*Rate;
                };
                if(!enough(limit)){
                    w.error("This WAV is longer than the current pattern. Choose a shorter take or a longer source.");
                    return;
                }
                int length=Step;
                while(length<limit && !enough(length))length+=Step;
                w.select(t,s);
                w.edit([&]{row.clips[s].notes.push_back({w.song.nextId++,0,length,row.sample.rootKey,110});});
            });
            place->setObjectName("placeRootSample");
        }
        if(w.song.rack.instruments[t].midiPort)
            menu.addAction("MIDI Out port…",this,[this,t]{w.midiOutPort(t);})->setObjectName("setMidiOutPort");
        if(w.song.tracks[t].ay.binding){
            menu.addAction(w.ay->missing(t)?"Relink missing AYPLUG…":"Open instrument…",this,[this,t]{w.ay->open(t);});
        }
        if(!w.song.tracks[t].isAudio())
            menu.addAction("Replace instrument…",this,[this,t]{w.picker(false,t);});
        menu.addAction("Rename track…",this,[this,t]{
            bool ok=false;
            auto label=QInputDialog::getText(this,"Rename track","Name",QLineEdit::Normal,w.trackTitle(t),&ok).simplified();
            if(ok && !label.isEmpty() && label!=w.trackTitle(t) && w.song.tracks[t].active)
                w.edit([&]{w.song.tracks[t].name=trackLabel(label).toUtf8().toStdString();});
        })->setObjectName("renameTrack");
    }
    auto* automation=menu.addMenu("Create automation clip");
    auto add=[&](Target target){
        automation->addAction(parameter(target),this,[this,first,target,t]{
            const auto cycle=w.song.cycle;
            const bool inside=cycle!=Cycle{} && first>=cycle.first && first<cycle.end;
            w.placeAutomation(target,t,inside?-1:first);
        });
    };
    add(Tempo);
    if(t>=0){
        automation->addSeparator();
        if(!w.song.rack.instruments[t].midiPort)add({Param::Gain,t+1});
        add({Param::Mute,t+1});
        if(w.song.rack.instruments[t].kinu){
            automation->addSeparator();
            for(auto p:KinuParams)add({p,t+1});
        }
        menu.addSeparator();
        menu.addAction("Remove track",this,[this,t]{
            // The empty slot may be reused before an outstanding decode or
            // plug-in handshake completes. Invalidate its ticket first.
            if(!w.song.tracks[t].active)return;
            ++w.libraryTicket[t];
            if(w.roll->armed())w.stopKeys();
            w.sound.stopPreview();w.syncKinu(true);w.mixer->cancelGesture();cancel();
            w.edit([&]{w.song.removeTrack(t);});
            reveal(w.track);
        })->setObjectName("removeTrack");
    }
    menu.exec(screen);
}
int Arrangement::hitPoint(const Automation& a,QPoint point) const{
    auto radius=w.prefs.touch?14.:8.;
    int result=-1;
    for(int i=0;i<int(a.keys.size());++i){
        auto dist=QLineF(point,automationPoint(a.id,a.keys[i])).length();
        if(dist<radius){result=i;radius=dist;}
    }
    return result;
}
int Arrangement::hitBend(const Automation& clip,QPoint pos) const{
    return curves::hitBend(clip,pos,w.prefs.touch,[&](const Key& k){return automationPoint(clip.id,k);});
}
void Arrangement::changePoint(Automation& a,int index,QPoint position,Qt::KeyboardModifiers mods) const{
    const auto* def=describe(a.target);
    auto& point=a.keys[index];
    auto r=automationRect(a.id);
    const int top=curveY(w,r,a.target,def->max),bottom=curveY(w,r,a.target,def->min);
    const double factor=std::clamp(double(bottom-position.y())/std::max(1,bottom-top),0.,1.);
    point.value=def->min+int(std::lround((def->max-def->min)*factor));
    if(bound(a.target) && a.info.steps)point.value=a.info.encode(a.info.native(point.value));
    if(index>0 && index+1<int(a.keys.size()))
        point.tick=std::clamp(tickAt(position.x(),mods.testFlag(Qt::ShiftModifier)?1:Step),
                               a.keys[index-1].tick+1,a.keys[index+1].tick-1);
}
void Arrangement::curveMenu(const Automation& a,QPoint pos){
    QMenu menu(this);
    const int index=hitPoint(a,pos);
    auto selected=a;
    menu.addAction("Edit automation clip…",this,[this,id=a.id,index]{w.editAutomation(id,std::max(index,0));});
    auto apply=[&]{
        if(!w.song.accepts(selected))return;
        for(auto& saved:w.song.automation)if(saved.id==selected.id && saved==a){
            w.edit([&]{saved=selected;});
            break;
        }
    };
    if(index<0){
        const int time=tickAt(pos.x());
        if(time>a.first && time<a.end && a.keys.size()<256){
            menu.addAction("Add point",this,[&,time]{
                auto it=std::lower_bound(selected.keys.begin(),selected.keys.end(),time,
                    [](const auto& k,int tick){return k.tick<tick;});
                if(it->tick==time)return;
                int point=int(it-selected.keys.begin());
                selected.keys.insert(it,Key{time,0,describe(a.target)->stepped});
                changePoint(selected,point,pos,{});
                apply();
            });
        }
    }else{
        if(index+1<int(selected.keys.size()) && !describe(a.target)->stepped){
            auto segment=[&](QString text,int tension,bool hold=false){
                menu.addAction(text,this,[&,index,tension,hold]{
                    selected.keys[index].hold=hold;selected.keys[index].tension=tension;apply();
                });
            };
            segment("Linear to next point",0);
            segment("Ease in · late",-50);
            segment("Ease out · early",50);
            segment("Hold to next point",0,true);
        }
        if(index>0 && index+1<int(selected.keys.size()))
            menu.addAction("Remove point",this,[&,index]{selected.keys.erase(selected.keys.begin()+index);apply();});
    }
    menu.addSeparator();
    menu.addAction("Loop this clip",this,[this,a]{editCycle({a.first,a.end});});
    menu.addAction("Remove automation clip",this,[this,id=a.id]{w.removeAutomation(id);});
    menu.exec(mapToGlobal(pos));
}
void Arrangement::beginCurve(const Automation& a,QPoint pos){
    selectedId=a.id;
    auto r=automationRect(a.id);
    auto index=hitPoint(a,pos);
    auto kind=CurveDrag::Move;
    if(index>=0)kind=CurveDrag::Point;
    else if((index=hitBend(a,pos))>=0)kind=CurveDrag::Bend;
    else if(handle(w,pos.x(),r.left(),r.right()+1)<0)kind=CurveDrag::Start;
    else if(handle(w,pos.x(),r.left(),r.right()+1)>0)kind=CurveDrag::End;
    curve=CurveDrag{kind,a,a,tickAt(pos.x()),index};
    if(kind==CurveDrag::Bend)setCursor(Qt::SizeVerCursor);
    else setCursor(kind==CurveDrag::Start || kind==CurveDrag::End?Qt::SizeHorCursor:Qt::ArrowCursor);
    update();
}
void Arrangement::updateDraft(QPoint pos,Qt::KeyboardModifiers mods){
    pointer=pos;
    const int tick=tickAt(pos.x());
    if(audioDrag){draftAudio(pos,mods);return;}
    if(range){
        auto& d=*range;
        if(!d.moved && d.anchor==tick)return;
        d.moved=true;
        const auto old=w.song.loopRange();
        switch(d.kind){
        case RangeDrag::Start:d.draft.first=std::min(tick,old.end-Step);break;
        case RangeDrag::End:d.draft.end=std::max(tick,old.first+Step);break;
        case RangeDrag::Move:{
            setCursor(Qt::ClosedHandCursor);
            const int delta=std::clamp(tick-d.anchor,-old.first,MaxSongTicks-old.end);
            d.draft={old.first+delta,old.end+delta};break;
        }
        case RangeDrag::Select:
            d.draft={std::min(d.anchor,tick),std::max(d.anchor,tick)};break;
        }
        update();return;
    }
    if(curve){
        auto& d=*curve;
        d.allowed=true;
        if(d.kind==CurveDrag::Bend){
            const int amount=curves::bend(d.original,d.point,pos.y()-press.y(),mods.testFlag(Qt::ShiftModifier));
            d.draft.keys[d.point].tension=amount;
            QToolTip::showText(mapToGlobal(pos+QPoint(10,-22)),QString("Bend %1%").arg(amount),this);
        }else if(d.kind==CurveDrag::Point){
            if(pos==press && d.draft.keys.size()==d.original.keys.size()){
                d.draft=d.original;d.moved=false;unsetCursor();QToolTip::hideText();update();return;
            }
            changePoint(d.draft,d.point,pos,mods);
            auto key=d.draft.keys[d.point];
            QToolTip::showText(mapToGlobal(pos+QPoint(10,-22)),timeAt(w.song,key.tick)+"   "+format(w.song,d.draft.target,key.value),this);
        }else{
            d.draft=d.original;
            int first=d.original.first, end=d.original.end, lane=d.original.lane;
            if(d.kind==CurveDrag::Start)first=std::min(end-Step,tick);
            else if(d.kind==CurveDrag::End)end=std::max(first+Step,tick);
            else{
                int delta=std::clamp(tick-d.anchor,-first,MaxSongTicks-end);
                first+=delta;end+=delta;
                // Horizontal origin lives in d.anchor; for a clip move the
                // pointer carries the latest viewport location between ticks.
                press=pos;
                const int row=rowAt(std::clamp(pos.y(),head(),std::max(head(),bottom()-1)));
                if(row>=0 && rows[row].track!=ownerRow(d.original))lane=rows[row].track;
            }
            d.allowed=d.draft.reposition(first,end,lane);
        }
        d.allowed=d.allowed && w.song.accepts(d.draft);
        d.moved=d.draft!=d.original;
        if(!d.allowed)setCursor(Qt::ForbiddenCursor);
        else if(d.kind==CurveDrag::Start || d.kind==CurveDrag::End)setCursor(Qt::SizeHorCursor);
        else if(d.kind==CurveDrag::Bend)setCursor(Qt::SizeVerCursor);
        else if(d.kind==CurveDrag::Point)
            setCursor(d.moved && (pos-press).manhattanLength()>=QApplication::startDragDistance()
                      ?Qt::ClosedHandCursor:Qt::ArrowCursor);
        else setCursor(d.moved?Qt::ClosedHandCursor:Qt::ArrowCursor);
        update();return;
    }
    if(block){
        auto& d=*block;
        if(!d.moved && tick==d.anchor && std::abs(pos.x()-press.x())<QApplication::startDragDistance())return;
        // Rebuild *all* fields (including source) on every move and
        // release. Backtracking or lifting Shift must undo a preview loop.
        d.draft=d.original;
        const int start=d.original.start(d.slot);
        if(d.resize){
            d.draft.length=std::clamp(tick-start,Step,MaxSongTicks-start);
            // A plain drag reveals hidden notes before repeating. Shift
            // sets the existing loop marker to the pre-drag right edge;
            // it never truncates the notes or copies them into new slots.
            if(mods.testFlag(Qt::ShiftModifier) && d.draft.length>d.original.length &&
               canRepeatVisible(d.track,d.slot))
                d.draft.source=d.original.length;
        }else{
            int delta=std::clamp(tick-d.anchor,-start,MaxSongTicks-start-d.original.length);
            if(delta)d.draft.first=start+delta;
        }
        d.moved=d.draft!=d.original;
        auto candidate=w.song.tracks[d.track];
        candidate.placements[d.slot]=d.draft;
        d.allowed=candidate.validPlacements();
        setCursor(!d.allowed?Qt::ForbiddenCursor:d.resize?Qt::SizeHorCursor:
                  d.moved?Qt::ClosedHandCursor:Qt::ArrowCursor);
        update();
    }
}
bool Arrangement::event(QEvent* e){
    const auto kind=e->type();
    const bool captured=range || curve || block || audioDrag || selectionGesture();
    if(panEvent(e,captured || dropRow>=0))return true;
    if(hand)return QWidget::event(e);
    if((kind==QEvent::ShortcutOverride || kind==QEvent::KeyPress) && !captured &&
            static_cast<QKeyEvent*>(e)->matches(QKeySequence::SelectAll)){
        if(kind==QEvent::KeyPress){
            selectedId=0;
            clips=clipsIn({xAt(0),-scroll->maximum(),xAt(MaxSongTicks)-xAt(0),scroll->maximum()*2+height()});
            update();
        }
        e->accept();return true;
    }
    if(kind==QEvent::ToolTip && !captured){
        auto* help=static_cast<QHelpEvent*>(e);
        const auto pos=help->pos();
        const int row=rowAt(pos.y());
        if(pos.x()>=left() && pos.y()<head()){
            QToolTip::showText(help->globalPos(),"Click or drag to seek · Ctrl-drag to loop · Double-click to clear range",this);
            return true;
        }
        if(row>=0 && !rows[row].target && pos.x()<left() && w.missingTrack(rows[row].track)){
            const auto title=w.trackTitle(rows[row].track).toHtmlEscaped();
            const auto tip="<span>"+title+"</span><br>Missing file or plug-in. Right-click to relink.";
            QToolTip::showText(help->globalPos(),tip,this,QRect(0,band(row).y(),left(),band(row).height()));
            return true;
        }
        if(row>=0 && rows[row].target && pos.x()>=left()){
            for(const auto& clip:w.song.automation){
                const auto box=automationRect(clip.id);
                if(!box.contains(pos))continue;
                QString hint=caption(w,clip.target,ownerRow(clip)).toHtmlEscaped();
                hint+=hitBend(clip,pos)>=0?"<br>Drag vertically to bend. Shift: fine. Right-click: reset.":
                    "<br>Right-click to add a point. Drag circles to move points. Double-click to edit.";
                QToolTip::showText(help->globalPos(),hint,this,QRect(pos-QPoint(2,2),QSize(5,5)));
                return true;
            }
        }
        if(row>=0 && rows[row].target && bound(*rows[row].target)){
            const auto target=*rows[row].target;
            const auto track=rows[row].track;
            QRect hit(0,band(row).y(),left(),band(row).height());
            if(pos.x()>=left())for(const auto& clip:w.song.automation){
                if(clip.target!=target || ownerRow(clip)!=track)continue;
                if(auto box=automationRect(clip.id);box.contains(pos)){hit=box;break;}
            }
            if(hit.contains(pos)){
                const auto label=boundCaption(w.song,target).toHtmlEscaped();
                QToolTip::showText(help->globalPos(),"<span>"+label+"</span>",this,hit);
                return true;
            }
        }
        if(row>=0 && !rows[row].target && pos.x()>=left()){
            const int track=rows[row].track,slot=slotAt(track,pos.x());
            if(w.song.tracks[track].sample.region){
                const auto hit=audioHit(track,pos);
                if(hit.index>=0){
                    const auto tip=w.song.tracks[track].audioAt(hit.index).data->source.missing?
                        "Recording missing. Double-click to locate the original WAV.":
                        hit.kind==AudioHit::Length?
                        "Drag sideways for fade length. Alt: free timing. Alt-click: reset.":
                        hit.kind==AudioHit::Bend?
                        "Drag vertically for curve. Ctrl: one side. Shift: both levels. Right-click for shape.":
                        "Double-click to edit audio or create a sampler. Drag to move. Drop a WAV to layer.";
                    QToolTip::showText(help->globalPos(),tip,this,
                        hit.kind==AudioHit::Body?QRect(pos-QPoint(2,2),QSize(5,5)):QRect(hit.center-QPoint(6,6),QSize(13,13)));
                    return true;
                }
            }
            if(slot>=0 && canRepeatVisible(track,slot) &&
                    !w.song.tracks[track].clips[slot].notes.empty() &&
                    cell(track,slot).right()-pos.x()<grip(w)){
                const auto& p=w.song.tracks[track].placements[slot];
                QToolTip::showText(help->globalPos(),
                    "Drag to reveal source ("+periodName(track,slot,p.source)+
                    ")\nShift+drag to repeat visible part ("+periodName(track,slot,p.length)+")",this,
                    cell(track,slot).intersected(QRect(pos.x()-grip(w),pos.y()-grip(w),2*grip(w),2*grip(w))));
                return true;
            }
        }
    }
    if(kind==QEvent::FocusOut || kind==QEvent::WindowDeactivate || kind==QEvent::Hide ||
            kind==QEvent::TouchCancel || kind==QEvent::UngrabMouse){
        if(captured)cancel();
        else unsetCursor();
    }else if(!captured){
        if(kind==QEvent::Leave)unsetCursor();
        if(kind==QEvent::Enter)updatePointer(static_cast<QEnterEvent*>(e)->position().toPoint(),
                                             QApplication::keyboardModifiers());
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
        if(kind==QEvent::DevicePixelRatioChange){
            if(underMouse())updatePointer(mapFromGlobal(QCursor::pos()),QApplication::keyboardModifiers());
            else unsetCursor();
        }
#endif
    }
    return QWidget::event(e);
}
void Arrangement::mouseMoveEvent(QMouseEvent* e){
    const auto pos=e->position().toPoint();
    if(selectionGesture()){selectionDraft(pos);return;}
    const bool body=(block && !block->resize) || (audioDrag && audioDrag->hit.kind==AudioHit::Body);
    if(body && clips.size()==1 && pos.y()>=head() && rowAt(pos.y())>=0 &&
       rowAt(pos.y())!=rowAt(press.y()) && std::abs(pos.y()-press.y())>=lineHeight()/2){
        groupMove=GroupMove{std::make_unique<Song>(w.song),block?block->anchor:audioDrag->anchor};
        block.reset();audioDrag.reset();selectionDraft(pos);return;
    }
    if(range || curve || block || audioDrag){
        updateDraft(pos,e->modifiers());return;
    }
    updatePointer(pos,e->modifiers());
}
void Arrangement::updatePointer(QPoint pos,Qt::KeyboardModifiers mods){
    const auto x=pos.x();
    if(x<left() || !rect().contains(pos)){unsetCursor();return;}
    // Use native shapes only where there is an actionable handle.
    if(pos.y()<head()){
        auto cycle=w.song.loopRange();
        int a=xAt(cycle.first),b=xAt(cycle.end);
        if(pos.y()<braceHeight(w) && w.song.cycle!=Cycle{} &&
                !mods.testFlag(Qt::ControlModifier)){
            if(handle(w,x,a,b)){setCursor(Qt::SizeHorCursor);return;}
            if(x>a && x<b && w.song.cycle!=Cycle{}){setCursor(Qt::ArrowCursor);return;}
        }
        setCursor(Qt::ArrowCursor);return;
    }
    const int row=rowAt(pos.y());
    if(row<0){unsetCursor();return;}
    const auto& line=rows[row];
    if(line.target){
        for(const auto& clip:w.song.automation){
            const auto r=automationRect(clip.id);
            if(!r.contains(pos))continue;
            if(hitPoint(clip,pos)>=0){setCursor(Qt::ArrowCursor);return;}
            if(hitBend(clip,pos)>=0){setCursor(Qt::SizeVerCursor);return;}
            if(handle(w,x,r.left(),r.right()+1)){setCursor(Qt::SizeHorCursor);return;}
            setCursor(Qt::ArrowCursor);return;
        }
        setCursor(Qt::ArrowCursor);return;
    }
    const auto& track=w.song.tracks[line.track];
    if(track.sample.region){
        const auto hit=audioHit(line.track,pos);
        if(hit.kind==AudioHit::Length)setCursor(Qt::SizeHorCursor);
        else if(hit.kind==AudioHit::Bend)setCursor(Qt::SizeVerCursor);
        else unsetCursor();
        return;
    }
    for(int s=0;s<int(track.clips.size());++s){
        auto r=cell(line.track,s);
        if(!track.clips[s].notes.empty() && r.contains(pos) && r.right()-x<std::min(grip(w),r.width()/3)){
            setCursor(Qt::SizeHorCursor);return;
        }
    }
    unsetCursor();
}
void Arrangement::mousePressEvent(QMouseEvent* e){
    if(e->button()!=Qt::RightButton && e->button()!=Qt::LeftButton)return;
    const auto pos=e->position().toPoint();
    const int x=pos.x(),y=pos.y(),tick=tickAt(x);
    const bool right=e->button()==Qt::RightButton;
    if(selectionGesture())return;
    press=pos;
    setFocus();
    if(y<head()){
        if(x<left())return;
        auto cycle=w.song.loopRange();
        int start=xAt(cycle.first),end=xAt(cycle.end);
        auto kind=RangeDrag::Select;
        if(y<braceHeight(w) && w.song.cycle!=Cycle{} &&
                !right && !(e->modifiers()&Qt::ControlModifier)){
            if(handle(w,x,start,end)<0)kind=RangeDrag::Start;
            else if(handle(w,x,start,end)>0)kind=RangeDrag::End;
            else if(w.song.cycle!=Cycle{} && x>=start && x<end)kind=RangeDrag::Move;
        }
        // The entire lower ruler is a scrub surface. Ordinary mouse jitter
        // cannot arm looping or put a range edit in the undo stack.
        if(!right && !e->modifiers().testFlag(Qt::ControlModifier) && kind==RangeDrag::Select){
            scrub=true;selectionDraft(pos);return;
        }
        range=RangeDrag{kind,tick,cycle,e->button()};
        setCursor(kind==RangeDrag::Start || kind==RangeDrag::End?Qt::SizeHorCursor:Qt::ArrowCursor);
        return;
    }
    const int row=rowAt(y);
    if(!right && selectionPress(pos,e->modifiers()))return;
    if(x<left() || (row>=0 && rows[row].target))clips.clear();
    if(row<0){
        selectedId=0;
        if(right)trackMenu(-1,x<left()?-1:std::min(tick,MaxSongTicks-Step),e->globalPosition().toPoint());
        else if(x<left() && w.freeTrack()>=0)w.addInstrument();
        update();return;
    }
    const auto [t,target]=rows[row];
    if(target){
        for(const auto& clip:w.song.automation){
            if(clip.target!=*target || ownerRow(clip)!=t || !automationRect(clip.id).contains(pos))continue;
            selectedId=clip.id;
            const auto body=automationRect(clip.id);
            const int point=hitPoint(clip,pos);
            if(right && point<0){
                const int bend=hitBend(clip,pos);
                if(bend>=0 && clip.keys[bend].tension){
                    const int id=clip.id;
                    w.edit([&]{for(auto& c:w.song.automation)if(c.id==id)c.keys[bend].tension=0;});
                    return;
                }
            }
            if((right || e->modifiers().testFlag(Qt::ControlModifier)) && point<0 &&
                    y>=body.top()+titleHeight(w) && clip.keys.size()<256){
                // Add a node in place. One press-drag-release, one history entry.
                const int time=tickAt(x,e->modifiers().testFlag(Qt::ShiftModifier)?1:Step);
                if(time>clip.first && time<clip.end){
                    auto draft=clip;
                    auto it=std::lower_bound(draft.keys.begin(),draft.keys.end(),time,
                        [](const auto& k,int tick){return k.tick<tick;});
                    const int index=int(it-draft.keys.begin());
                    if(it->tick!=time){
                        draft.keys.insert(it,Key{time,0,describe(clip.target)->stepped});
                        changePoint(draft,index,pos,e->modifiers());
                        curve=CurveDrag{CurveDrag::Point,clip,std::move(draft),tick,index,true,true};
                        unsetCursor();
                        update();return;
                    }
                }
            }
            if(right){
                const auto snapshot=clip;
                curveMenu(snapshot,pos);
            }else beginCurve(clip,pos);
            return;
        }
        if(x<left() && (bound(*target) || t<0))w.showAutomationMenu(e->globalPosition().toPoint(),*target);
        else if(x>=left())w.placeAutomation(*target,t,std::min(tick,MaxSongTicks-Step));
        else chooseAutomation(t);
        return;
    }
    selectedId=0;
    if(muteRect(row).contains(pos)){
        if(right)w.automation({Param::Mute,t+1});else w.mute(t);
        return;
    }
    if(right){
        w.select(t,w.slot);
        trackMenu(t,x<left()?-1:std::min(tick,MaxSongTicks-Step),e->globalPosition().toPoint());
        return;
    }
    if(x<left() && y>=band(row).center().y()+2 && w.song.rack.instruments[t].midiPort){
        w.select(t,w.slot);
        w.midiOutPort(t);
        return;
    }
    if(w.song.tracks[t].isAudio()){
        w.select(t,0);if(x>=left())beginAudio(t,pos);
        return;
    }
    const int s=slotAt(t,x);
    w.select(t,s<0?w.slot:s);
    if(s>=0 && !w.song.tracks[t].clips[s].notes.empty()){
        const auto p=w.song.tracks[t].placements[s];
        const auto body=cell(t,s);
        const bool resize=body.right()-x<std::min(grip(w),body.width()/3);
        block=PlacementDrag{t,s,tick,p,p,resize};
        if(resize)setCursor(Qt::SizeHorCursor);
    }
}
void Arrangement::mouseReleaseEvent(QMouseEvent* e){
    if(selectionGesture()){
        if(e->button()==Qt::LeftButton)selectionRelease(e->position().toPoint());
        return;
    }
    // A coalesced mouse/touch stream may deliver the final position only on release.
    if(range || block || curve || audioDrag)updateDraft(e->position().toPoint(),e->modifiers());
    if(audioDrag){
        finishAudio(e->modifiers());
        updatePointer(e->position().toPoint(),e->modifiers());return;
    }
    if(range){
        const auto drag=*range;
        range.reset();unsetCursor();update();
        if(drag.moved){
            if(drag.draft.valid())editCycle(drag.draft);
        }else if(drag.button==Qt::RightButton)w.signature(drag.anchor);
        else w.seek(drag.anchor);
        updatePointer(e->position().toPoint(),e->modifiers());
        return;
    }
    if(curve){
        auto d=std::move(*curve);
        curve.reset();unsetCursor();update();
        if(d.kind==CurveDrag::Point || d.kind==CurveDrag::Bend)QToolTip::hideText();
        if(d.allowed && d.moved)for(auto& clip:w.song.automation)if(clip==d.original){
            w.edit([&]{clip=d.draft;});
            reveal(w.track,d.draft.id);break;
        }
        updatePointer(e->position().toPoint(),e->modifiers());
        return;
    }
    if(block){
        const auto d=*block;
        block.reset();unsetCursor();update();
        if(d.moved && d.allowed && w.song.tracks[d.track].placements[d.slot]==d.original)
            placeAt(d.track,d.slot,d.draft);
        updatePointer(e->position().toPoint(),e->modifiers());
    }
}
void Arrangement::mouseDoubleClickEvent(QMouseEvent* e){
    if(e->button()!=Qt::LeftButton)return;
    const auto pos=e->position().toPoint();
    cancel();
    if(pos.y()<head()){
        if(pos.x()>=left() && w.song.cycle!=Cycle{})editCycle({});
        return;
    }
    const auto i=rowAt(pos.y());
    if(i<0){if(pos.x()>=left()&&w.freeTrack()>=0)w.addInstrument();return;}
    const auto [t,target]=rows[i];
    if(target){
        for(const auto& a:w.song.automation)
            if(a.target==*target && ownerRow(a)==t && automationRect(a.id).contains(pos)){
                w.editAutomation(a.id,hitPoint(a,pos));return;
            }
        return;
    }
    if(w.song.tracks[t].isAudio()){
        if(!muteRect(i).contains(pos)){
            if(w.song.tracks[t].emptyAudio){importAudio(w,tickAt(pos.x()),{},t);return;}
            auto hit=audioHit(t,pos);
            if(pos.x()<left())editAudioClip(w,t);
            else if(hit.kind==AudioHit::Body && hit.index>=0)editAudioClip(w,t,hit.index);
        }
        return;
    }
    if(pos.x()<left()){
        if(muteRect(i).contains(pos))return;
        w.select(t,w.slot);
        if(w.song.rack.instruments[t].midiPort)w.midiOutPort(t);
        else if(w.song.tracks[t].ay.binding)w.ay->open(t);
        else if(w.song.tracks[t].external.binding)w.editVst(t);
        else if(w.song.rack.instruments[t].kinu)w.editKinu(t);
        else w.picker(false,t);
        return;
    }
    const auto& tr=w.song.tracks[t];
    int s=slotAt(t,pos.x());
    const int clicked=std::min(MaxSongTicks-1,tickAt(pos.x(),1));
    const bool covered=s>=0 && tr.clips[s].notes.empty() && !tr.originalLayout() &&
        !tr.clips[1-s].notes.empty() && tr.start(s)<tr.end(1-s) && tr.end(s)>tr.start(1-s);
    if(s<0 || covered){
        // An empty hint is not reserved space. If another clip moved
        // across it, fit the new part only into the still-empty range.
        if(s<0)s=tr.clips[0].notes.empty()?0:tr.clips[1].notes.empty()?1:-1;
        if(s<0){
            w.status->setText("Both patterns are in use. Move or repeat one, or add another track.");
            return;
        }
        const int bar=w.song.meter.position(clicked).bar;
        int first=w.song.meter.tick({bar,1,0});
        const int other=1-s;
        int limit=MaxSongTicks;
        if(!tr.clips[other].notes.empty()){
            if(tr.start(other)>clicked)limit=tr.start(other);
            else first=std::max(first,tr.end(other));
        }
        const int length=std::min(ClipTicks,limit-first);
        if(length<Step || !placeAt(t,s,{length,length,first}))return;
    }
    w.select(t,s);
    // Use the clicked passage, not the nearest beat or the playhead.
    // Pixel boundaries match the painted blocks even at fractional DPI.
    const int base=tr.start(w.slot),source=tr.placements[w.slot].source;
    int origin=base+std::max(0,(std::min(clicked,tr.end(w.slot)-1)-base)/source)*source;
    while(origin>base && xAt(origin)>pos.x())origin-=source;
    while(origin+source<tr.end(w.slot) && xAt(origin+source)<=pos.x())origin+=source;
    const int at=std::clamp(tickAt(pos.x(),1),origin,std::min(tr.end(w.slot),origin+source)-1);
    w.changeView(View::Piano,at);
}
namespace {
// A drag may outlive the selected row or a directory scan. Resolve its key
// just once, then recheck the cached row and the source on move and drop.
QString droppedWav(const QDropEvent* e){
    if(e->source() || !e->mimeData()->hasUrls())return {};
    const auto files=e->mimeData()->urls();
    if(files.size()!=1 || !files.front().isLocalFile() || !files.front().host().isEmpty())return {};
    const auto path=files.front().toLocalFile();
    return path.endsWith(".wav",Qt::CaseInsensitive)?path:QString{};
}
bool validSource(const Arrangement& a,const QDropEvent* e){
    const auto& w=a.w;
    if(!e->possibleActions().testFlag(Qt::CopyAction))return false;
    if(!e->source())return !droppedWav(e).isEmpty();
    if(e->source()==w.browser->project->list)return w.browser->project->validDrag(e);
    if(e->source()==w.browser->view)
        return w.browser->sample &&
            e->mimeData()->data("application/x-ayaori-sample")==QByteArray::number(w.browser->sequence);
    if(e->source()!=w.browser->catalog->findChild<QListView*>("catalogResults"))return false;
    const auto idx=w.library->index(a.dropEntry,0);
    return idx.isValid() && idx.flags().testFlag(Qt::ItemIsDragEnabled) &&
           e->mimeData()->data("application/x-ayaori-catalog")==idx.data(Qt::UserRole).toString().toUtf8();
}
int destination(const Arrangement& a,const QDropEvent* e){
    const auto point=e->position().toPoint();
    if(!a.rect().contains(point) || point.x()>=a.left()+a.span() || point.y()<a.head() || point.y()>=a.bottom())return -1;
    const int row=a.rowAt(point.y());
    if(e->source()==a.w.browser->project->list){
        if(point.x()<a.left())return -1;
        const int track=row<0?a.w.freeTrack():a.rows[row].track;
        if(!a.w.browser->project->acceptsDrop(track))return -1;
        if(row>=0 && a.rows[row].target)return -1;
        return row<0?int(a.rows.size()):row;
    }
    if(row<0)return a.w.freeTrack()<0?-1:int(a.rows.size());
    if(a.rows[row].target)return -1;
    // Body drops append independent placements. Never treat a file-manager
    // drop onto a header or an instrument as a request to replace it.
    if(!e->source())return point.x()>=a.left() && a.w.song.tracks[a.rows[row].track].isAudio()?row:-1;
    if(a.w.song.tracks[a.rows[row].track].isAudio() && a.dropEntry>=0){
        const auto* entry=a.w.library->entry(a.dropEntry);
        if(!entry || entry->device!=Device::Wave)return -1;
    }
    // An automation lane is not an implicit invitation to replace its synth.
    return row;
}
void acceptCopy(QDropEvent* e){e->setDropAction(Qt::CopyAction);e->accept();}
}
void Arrangement::dragEnterEvent(QDragEnterEvent* e){
    dropRow=dropEntry=-1;
    if(e->source() && e->source()==w.browser->catalog->findChild<QListView*>("catalogResults")){
        const auto key=QString::fromUtf8(e->mimeData()->data("application/x-ayaori-catalog"));
        if(key.isEmpty())return;
        for(int i=0;i<w.library->rowCount();++i)
            if(w.library->entry(i)->key==key){dropEntry=i;break;}
    }
    if(!validSource(*this,e))return;
    // Some QPA backends return from exec() on Escape without a DragLeave.
    // The source owns its MIME object exactly for the lifetime of the drag.
    disconnect(dropRelease);
    if(dropEntry>=0)w.browser->catalog->previewDrop(true);
    dropRelease=connect(e->mimeData(),&QObject::destroyed,this,[this]{
        if(dropEntry>=0)w.browser->catalog->previewDrop(false);
        if(dropRow>=0 || dropEntry>=0){dropRow=dropEntry=-1;update();}
    });
    // Entering over the ruler must still allow movement to a valid lane.
    dropRow=destination(*this,e);
    acceptCopy(e);update();
}
void Arrangement::dragMoveEvent(QDragMoveEvent* e){
    const int next=validSource(*this,e)?destination(*this,e):-1;
    if(next!=dropRow){dropRow=next;update();}
    if(next>=0)acceptCopy(e);else e->ignore();
}
void Arrangement::dragLeaveEvent(QDragLeaveEvent* e){
    if(dropEntry>=0)w.browser->catalog->previewDrop(false);
    dropRow=dropEntry=-1;update();e->accept();
}
void Arrangement::dropEvent(QDropEvent* e){
    const int row=validSource(*this,e)?destination(*this,e):-1;
    if(dropEntry>=0)w.browser->catalog->previewDrop(false);
    const auto* item=w.library->entry(dropEntry);
    dropRow=dropEntry=-1;update();
    if(row<0){e->ignore();return;}
    const int target=row==int(rows.size())?w.freeTrack():rows[row].track;
    const int tick=std::min(tickAt(e->position().toPoint().x()),MaxSongTicks-Step);
    if(!e->source()){
        importAudio(w,tick,droppedWav(e),target);acceptCopy(e);return;
    }
    if(e->source()==w.browser->project->list){
        if(w.browser->project->drop(target,tick))acceptCopy(e);else e->ignore();
        return;
    }
    // A rescan during either prompt can invalidate model pointers.
    const std::optional<Entry> entry=item?std::optional<Entry>(*item):std::nullopt;
    const bool append=w.song.tracks[target].isAudio() && e->position().toPoint().x()>=left();
    if(!append && channelVisible(w.song,target) && (!entry || entry->device!=Device::Vst3)){
        const auto before=std::make_unique<Song>(w.song);
        const auto request=w.libraryTicket[target];
        const auto sample=w.browser->sequence;
        QMessageBox confirm(QMessageBox::Question,"Replace instrument",{},QMessageBox::Yes|QMessageBox::Cancel,this);
        confirm.setObjectName("confirmReplacement");
        confirm.setTextFormat(Qt::PlainText);
        const bool clip=bool(w.song.tracks[target].sample.region);
        confirm.setText((clip?"Replace the WAV on ":"Replace the instrument on ")+w.trackTitle(target)+"?");
        confirm.setInformativeText(clip?"Reset the trim. Keep placement, timing, routing and effects.":
                                       "Keep this track’s notes, routing and effects.");
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.button(QMessageBox::Yes)->setText("Replace");
        if(confirm.exec()!=QMessageBox::Yes || *before!=w.song || request!=w.libraryTicket[target] ||
           (!entry && sample!=w.browser->sequence)){e->ignore();return;}
    }
    const auto& channel=w.song.tracks[target];
    const int place=channel.active && !append?-1:tick;
    if(entry)w.install(*entry,target,0,false,false,place);
    else if(place>=0 || channel.isAudio()){
        ++w.libraryTicket[target];
        if(!placeAudio(w,target,w.browser->sample,QFileInfo(w.browser->selection).completeBaseName(),place)){
            e->ignore();return;
        }
    }else w.browser->attach(target);
    acceptCopy(e);
}
}
