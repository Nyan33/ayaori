// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include "kinu_region.hpp"
#include "src/devices/ui/graphs.hpp"
#include "src/devices/ui/insert_list.hpp"
#include <QAccessible>
#include <QDir>
#include <QEnterEvent>
#include <QMenu>
#include <QTimer>
#include <QSlider>
#include <QTemporaryDir>
#include <QTouchEvent>
#include <algorithm>
#include <cmath>
#include <vector>

namespace ui {
namespace {
void pump(){
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();QApplication::processEvents();
}
int symbols(qreal dpi){
    // Exercise the vectors themselves, including rarely shown actions such
    // as slide and rescan. Count only pixels clear of the AA fringe.
    for(const int size:{16,20,23}){
        std::vector<QImage> all;
        for(int i=0;i<int(G::Count);++i){
            const int side=qCeil((size+6)*dpi);
            QImage mark(side,side,QImage::Format_ARGB32_Premultiplied);
            mark.setDevicePixelRatio(dpi);mark.fill(Qt::transparent);
            {
                QPainter painter(&mark);
                glyph(painter,G(i),QRectF(3,3,size,size),Qt::white);
            }
            int inkPixels=0;
            for(int y=0;y<side;++y)for(int x=0;x<side;++x)if(qAlpha(mark.pixel(x,y))>96){
                ++inkPixels;
                CHECK(x>=int(3*dpi) && y>=int(3*dpi));
                CHECK(x<side-int(3*dpi) && y<side-int(3*dpi));
            }
            CHECK(inkPixels>8*dpi*dpi);
            CHECK(std::find(all.begin(),all.end(),mark)==all.end());
            all.push_back(mark);
        }
    }
    std::printf("Glyphs: %d distinct, at 16/20/23 logical px, %.2fx.\n",int(G::Count),dpi);
    return 0;
}
void score(Song& s){
    s.activate(0);s.activate(1);
    auto& t=s.tracks[0];t.name="Bass";t.generator=1;
    auto& d=s.tracks[1];d.name="Chords";d.generator=2;
    s.scaleMode=2;s.scaleRoot=0;s.scaleSnap=true;
    for(int beat:{0,2,4,6})t.clips[0].notes.push_back({s.nextId++,beat*PPQ,PPQ,beat%4==0?48:55,92});
    for(int pitch:{48,51,55})d.clips[0].notes.push_back({s.nextId++,0,2*PPQ,pitch,86});
    for(int pitch:{46,50,53})d.clips[0].notes.push_back({s.nextId++,4*PPQ,2*PPQ,pitch,84});
}
void enter(QWidget* button,QPoint p){
    const auto global=button->mapToGlobal(p);
    QEnterEvent event(p,button->window()->mapFromGlobal(global),global);
    QApplication::sendEvent(button,&event);
}
void leave(QWidget* button){
    QEvent event(QEvent::Leave);QApplication::sendEvent(button,&event);
}
bool accessible(QWidget* widget){
    auto* a=QAccessible::queryAccessibleInterface(widget);
    return a && !a->text(QAccessible::Name).trimmed().isEmpty() &&
        !a->text(QAccessible::Name).contains('\t') && !widget->toolTip().isEmpty();
}
int targets(Window& w){
    std::vector<QRect> occupied;
    for(auto* row:{w.transport,w.tools}){
        for(auto* item:row->parentWidget()->findChildren<QWidget*>()){
            if(!item->isVisible())continue;
            if(!dynamic_cast<Button*>(item) && !qobject_cast<QComboBox*>(item) && item!=w.tempo)continue;
            const auto box=QRect(item->mapTo(&w,QPoint()),item->size());
            CHECK(w.rect().contains(box));
            CHECK(box.width()>=(w.prefs.touch?44:30) && box.height()>=(w.prefs.touch?44:30));
            auto inset=box.adjusted(4,4,-4,-4);
            for(auto p:{box.center(),inset.topLeft(),inset.topRight(),inset.bottomLeft(),inset.bottomRight()}){
                const auto* at=w.childAt(p);
                CHECK(at && (item==at || item->isAncestorOf(at)));
            }
            for(const auto& old:occupied)CHECK(!box.intersects(old));
            occupied.push_back(box);
        }
    }
    CHECK(occupied.size()>=12);
    return 0;
}

static int rackPointers(){
    namespace rack=ayaori::devices::ui;
    const auto song=std::make_unique<Song>();
    auto& fx=song->rack.bus[0];
    const int slot=fx.append(devices::Fx::Eq);
    CHECK(slot>0 && fx.append(devices::Fx::Delay)>0);
    using List=rack::InsertList;
    int begun=0,stopped=0,finished=0;
    auto saved=fx;
    const rack::Edits edits{[&]{++begun;saved=fx;},[]{},[&]{++finished;},[&]{++stopped;fx=saved;}};
    QWidget parent;List list(edits,&parent);
    list.resize(440,100);list.sync(&fx,slot,100);
    auto mix=list.bounds(slot,List::Mix).center(), grip=list.bounds(slot,List::Grip).center();
    sendMouse(&list,mix,QEvent::MouseMove,Qt::NoButton);
    CHECK(list.cursor().shape()==Qt::SizeVerCursor);
    sendMouse(&list,grip,QEvent::MouseMove,Qt::NoButton);
    CHECK(list.cursor().shape()==Qt::ArrowCursor);
    sendMouse(&list,mix,QEvent::MouseButtonPress);
    sendMouse(&list,mix+QPoint(0,20),QEvent::MouseMove);
    CHECK(list.cursor().shape()==Qt::SizeVerCursor && begun==1 && saved!=fx);
    QFocusEvent lost(QEvent::FocusOut);
    QApplication::sendEvent(&list,&lost);
    CHECK(stopped==1 && saved==fx && list.cursor().shape()==Qt::ArrowCursor);
    sendMouse(&list,grip,QEvent::MouseButtonPress);
    sendMouse(&list,grip+QPoint(0,List::Row),QEvent::MouseMove);
    CHECK(list.cursor().shape()==Qt::ClosedHandCursor);
    key(list,Qt::Key_Escape);
    CHECK(list.cursor().shape()==Qt::ArrowCursor && saved==fx);

    rack::View view;view.bus=0;view.slotId=slot;
    rack::Plot graph(devices::Page::Eq,*song,view,edits);
    graph.resize(500,220);
    graph.selectBand=[&](int i){view.band=i;};
    const auto hz=fx.get<devices::Equalizer>(slot).bands[3].hz;
    const auto grid=QRectF(graph.rect()).adjusted(37,16,-24,-27);
    const auto dot=QPoint(qRound(grid.left()+grid.width()*std::log(hz/20.)/std::log(1000.)),qRound(grid.center().y()));
    sendMouse(&graph,dot,QEvent::MouseMove,Qt::NoButton);
    CHECK(graph.cursor().shape()==Qt::ArrowCursor);
    sendMouse(&graph,dot,QEvent::MouseButtonPress);
    CHECK(graph.cursor().shape()==Qt::ArrowCursor && begun==2);
    sendMouse(&graph,dot+QPoint(13,-22),QEvent::MouseMove);
    CHECK(graph.cursor().shape()==Qt::ClosedHandCursor && saved!=fx);
    QApplication::sendEvent(&graph,&lost);
    CHECK(graph.cursor().shape()==Qt::ArrowCursor && saved==fx && stopped==2);

    devices::KinuSource source;
    auto pcm=std::make_shared<Sample>();pcm->rate=48000;pcm->channels=1;pcm->pcm.resize(4800);
    source.load(pcm,60);
    KinuRegion region(source,amber);region.resize(480,128);
    region.begin=[&]{++begun;};region.updateDraft=[]{};
    region.finish=[&](bool commit){if(commit)++finished;else ++stopped;};
    sendMouse(&region,{12,12},QEvent::MouseButtonPress);
    sendMouse(&region,{88,12},QEvent::MouseMove);
    CHECK(source.first>0 && region.cursor().shape()==Qt::SizeHorCursor);
    key(region,Qt::Key_Escape);
    CHECK(source.first==0 && stopped==3 && region.cursor().shape()==Qt::ArrowCursor);
    sendMouse(&region,{12,12},QEvent::MouseButtonPress);
    sendMouse(&region,{88,12},QEvent::MouseMove);
    QApplication::sendEvent(&region,&lost);
    CHECK(source.first==0 && stopped==4 && region.cursor().shape()==Qt::ArrowCursor && !finished);
    std::puts("Rack pointers: Mix, insert reorder, EQ band and Kinu trims cancel without edits.");
    return 0;
}
int touch(Window& w){
    auto r=w.roll;
    CHECK(w.prefs.touch && r->testAttribute(Qt::WA_AcceptTouchEvents));
    CHECK(!targets(w));
    QPointingDevice pad("Icon test",906,QInputDevice::DeviceType::TouchScreen,
                        QPointingDevice::PointerType::Finger,QInputDevice::Capability::Position,5,0);
    using State=QEventPoint::State;
    auto contact=[&](int id,QPoint p,State s){
        return QEventPoint(id,s,r->mapTo(&w,p),r->mapToGlobal(p));
    };
    auto send=[&](QEvent::Type kind,QList<QEventPoint> points){
        QTouchEvent event(kind,&pad,Qt::NoModifier,points);
        QApplication::sendEvent(r,&event);return event.isAccepted();
    };
    const auto existing=w.clip();
    auto note=r->noteRect(existing.notes.front());
    const QPoint edge(note.right()-1,note.center().y()), body=note.center();
    CHECK(send(QEvent::TouchBegin,{contact(1,edge,State::Pressed)}) && r->drag);
    CHECK(send(QEvent::TouchUpdate,{contact(1,edge+QPoint(44,0),State::Updated)}));
    CHECK(send(QEvent::TouchCancel,{}));
    CHECK(!r->drag && w.clip()==existing && r->cursor().shape()==Qt::ArrowCursor);
    CHECK(send(QEvent::TouchBegin,{contact(1,body,State::Pressed)}));
    CHECK(send(QEvent::TouchUpdate,{contact(1,body,State::Stationary),contact(2,body+QPoint(55,20),State::Pressed)}));
    CHECK(!r->drag && r->pinch && r->cursor().shape()==Qt::ArrowCursor);
    CHECK(send(QEvent::TouchCancel,{}));
    CHECK(!r->pinch && w.clip()==existing);
    std::puts("Touch: real Qt touch sequences cancelled trim and pinch; control targets >=44.");
    return 0;
}
int pointers(Window& w){
    auto* r=w.roll;
    const auto original=w.clip();
    auto note=r->noteRect(original.notes.front());
    const QPoint body=note.center(),edge(note.right()-1,body.y());
    const QPoint moved=body+QPoint(48,0);
    auto hover=[](QWidget* x,QPoint p){sendMouse(x,p,QEvent::MouseMove,Qt::NoButton);};
    hover(r,body);CHECK(r->cursor().shape()==Qt::ArrowCursor);
    sendMouse(r,body,QEvent::MouseButtonPress);
    CHECK(r->cursor().shape()==Qt::ArrowCursor && r->drag);
    sendMouse(r,moved,QEvent::MouseMove);
    CHECK(r->cursor().shape()==Qt::ClosedHandCursor);
    const auto top=QPoint(r->gridRect().right()-1,7);
    sendMouse(r,top,QEvent::MouseMove);
    CHECK(r->cursor().shape()==Qt::ClosedHandCursor);
    leave(r);CHECK(r->cursor().shape()==Qt::ClosedHandCursor);
    key(w,Qt::Key_Escape);CHECK(!r->drag);
    sendMouse(r,top,QEvent::MouseButtonRelease);
    CHECK(!r->drag && w.clip()==original && r->cursor().shape()==Qt::ArrowCursor);
    enter(r,edge);CHECK(r->cursor().shape()==Qt::SizeHorCursor);
    leave(r);CHECK(r->cursor().shape()==Qt::ArrowCursor);
    hover(r,top);CHECK(r->cursor().shape()==Qt::SizeHorCursor);
    QFocusEvent lost(QEvent::FocusOut);QApplication::sendEvent(r,&lost);
    CHECK(r->cursor().shape()==Qt::ArrowCursor);
    QMouseEvent copy(QEvent::MouseButtonPress,body,r->mapToGlobal(body),Qt::LeftButton,Qt::LeftButton,Qt::ControlModifier);
    QApplication::sendEvent(r,&copy);
    sendMouse(r,moved,QEvent::MouseMove);
    CHECK(r->drag && r->cursor().shape()==Qt::DragCopyCursor);
    key(w,Qt::Key_Escape);CHECK(w.clip()==original && r->cursor().shape()==Qt::ArrowCursor);
    auto lower=QPoint(note.x()+3,r->height()-8);
    if(r->velocityLane)tap(r,{12,r->gridRect().bottom()+8});
    hover(r,lower);CHECK(r->cursor().shape()==Qt::ArrowCursor);
    tap(r,{12,r->gridRect().bottom()+8});hover(r,lower);
    CHECK(r->cursor().shape()==Qt::SizeVerCursor);
    QApplication::sendEvent(r,&lost);CHECK(r->cursor().shape()==Qt::ArrowCursor);
    key(*r,Qt::Key_E);hover(r,edge);CHECK(r->cursor().shape()==Qt::ArrowCursor);
    key(*r,Qt::Key_V);hover(r,edge);CHECK(r->cursor().shape()==Qt::SizeHorCursor);
    sendMouse(r,body,QEvent::MouseButtonPress);
    sendMouse(r,moved,QEvent::MouseMove);
    sendMouse(r,{-15,body.y()},QEvent::MouseButtonRelease);
    CHECK(!r->drag && r->cursor().shape()==Qt::ArrowCursor && w.clip()==original);
    std::puts("Piano roll: Arrow -> drag/copy -> Escape; trim, source, velocity, release outside and focus out passed.");

    key(w,Qt::Key_F6);pump();
    auto* a=w.arrange;
    auto slot=a->cell(0,0);
    const auto resize=QPoint(slot.right()-1,slot.center().y());
    hover(a,resize);CHECK(a->cursor().shape()==Qt::SizeHorCursor);
    leave(a);CHECK(a->cursor().shape()==Qt::ArrowCursor);
    enter(a,resize);CHECK(a->cursor().shape()==Qt::SizeHorCursor);
    sendMouse(a,resize,QEvent::MouseButtonPress);
    sendMouse(a,resize+QPoint(60,0),QEvent::MouseMove);
    const auto was=w.song.tracks[0].placements[0];
    CHECK(a->block && a->block->resize && a->block->track==0);
    QApplication::sendEvent(a,&lost);
    sendMouse(a,resize+QPoint(60,0),QEvent::MouseButtonRelease);
    CHECK(w.song.tracks[0].placements[0]==was && !a->block && a->cursor().shape()==Qt::ArrowCursor);
    const auto id=w.placeAutomation({Param::Gain,1},0,4*PPQ,12*PPQ);CHECK(id);
    const auto existing=*w.song.clipById(id);
    const auto point=a->automationPoint(id,existing.keys.back());
    const auto box=a->automationRect(id);
    const QPoint block(a->xAt(8*PPQ),box.top()+7);
    const QPoint handle(box.right()-1,box.top()+7);
    for(auto p:{point,block}){
        hover(a,p);CHECK(a->cursor().shape()==Qt::ArrowCursor);
        sendMouse(a,p,QEvent::MouseButtonPress);CHECK(a->cursor().shape()==Qt::ArrowCursor);
        auto next=p+(p==point?QPoint(-30,16):QPoint(70,0));
        sendMouse(a,next,QEvent::MouseMove);
        CHECK(a->cursor().shape()==Qt::ClosedHandCursor);
        key(w,Qt::Key_Escape);sendMouse(a,next,QEvent::MouseButtonRelease);
        CHECK(*w.song.clipById(id)==existing && a->cursor().shape()==Qt::ArrowCursor);
    }
    hover(a,handle);CHECK(a->cursor().shape()==Qt::SizeHorCursor);
    leave(a);CHECK(a->cursor().shape()==Qt::ArrowCursor);
#if QT_VERSION >= QT_VERSION_CHECK(6,6,0)
    // The smoke platform does not move between physical displays. Exercise
    // notification handling independently of the launch DPI matrix.
    QEvent dpi(QEvent::DevicePixelRatioChange);
    QApplication::sendEvent(a,&dpi);CHECK(a->cursor().shape()==Qt::ArrowCursor);
#endif
    std::puts("Playlist: native resize, focus-out rollback, arrow on automation, drag, Escape, leave passed.");
    w.changeView(View::Mixer);pump();
    auto* master=w.findChild<QSlider*>("gain"+QString::number(devices::Master));
    CHECK(master && master->isVisible() && master->cursor().shape()==Qt::SizeVerCursor);
    const auto start=master->value();
    const auto dest=QPoint(master->width()/2,master->height()-5);
    sendMouse(master,master->rect().center(),QEvent::MouseButtonPress);
    sendMouse(master,dest,QEvent::MouseMove);CHECK(master->value()!=start);
    QApplication::sendEvent(master,&lost);
    sendMouse(master,dest,QEvent::MouseButtonRelease);
    CHECK(master->value()==start && w.song.master==start);
    return 0;
}
}
int iconSmoke(const QString& dir){
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir root;CHECK(root.isValid());
    CHECK(!rackPointers());
    auto owner=std::make_unique<Window>(true,root.filePath("local.json"),root.path());
    auto& w=*owner;w.resize(1440,900);
    w.show();w.activateWindow();pump();
    auto snap=[&](QString name){pump();return w.grab().save(dir+"/"+name+".png");};
    CHECK(!symbols(w.devicePixelRatioF()));
    CHECK(w.mode==View::Arrange && !w.roll->isVisible());
    CHECK(snap("Startup"));
    auto s=std::make_unique<Song>(Song::blank());score(*s);CHECK(s->valid());
    w.load(*s);w.select(0,0);key(w,Qt::Key_F7);pump();
    CHECK(w.mode==View::Piano && w.roll->isVisible());
    auto panel=[&](QString name){
        pump();
        auto strip=w.grab(QRect(0,0,w.width(),w.roll->mapTo(&w,QPoint()).y()));
        return strip.save(dir+"/"+name+".png");
    };
    if(!w.loop->isChecked())w.loop->click();
    CHECK(panel("Panel-On"));CHECK(snap("Piano-Roll"));
    const auto on=w.loop->grab().toImage();
    w.loop->click();CHECK(panel("Panel-Off"));
    CHECK(on!=w.loop->grab().toImage());w.loop->click();
    for(auto* row:{w.transport,w.tools}){
        for(auto* key:row->parentWidget()->findChildren<QToolButton*>()){
            if(!key->isVisible() || !dynamic_cast<Button*>(key))continue;
            CHECK(accessible(key) && key->cursor().shape()==Qt::ArrowCursor);
        }
    }
    CHECK(accessible(w.gridSnap) && accessible(w.scaleRoot) && accessible(w.scaleMode));
    CHECK(w.loop->accessibleName()=="Loop selection");
    CHECK(w.loop->accessibleDescription().contains("ruler"));
    CHECK(w.play->accessibleDescription().contains("Space"));
    CHECK(w.scaleSnap->symbol==G::PitchSnap);
    CHECK(w.browseButton->symbol==G::Browser && w.views[0]->symbol==G::Arrange);
    auto* back=w.findChild<QToolButton*>("backToArrangement");
    CHECK(back && dynamic_cast<Button*>(back) && static_cast<Button*>(back)->symbol==G::Return);
    auto* access=QAccessible::queryAccessibleInterface(w.loop);
    CHECK(access && access->state().checked && !access->state().disabled);
    w.play->setFocus(Qt::MouseFocusReason);pump();key(*w.play,Qt::Key_Tab);pump();
    CHECK(w.loop->hasFocus());
    CHECK(w.loop->grab().toImage()!=on && panel("RealTab"));
    key(*w.loop,Qt::Key_Space);
    CHECK(!access->state().checked && !w.sound.playing());
    key(*w.loop,Qt::Key_Return);
    CHECK(access->state().checked && !w.sound.playing());
    // A click can stay on the same focus widget; Space then belongs to
    // transport, even if the previous operation was keyboard navigation.
    tap(w.loop,w.loop->rect().center());
    CHECK(!w.loop->isChecked() && !w.sound.playing());
    key(*w.loop,Qt::Key_Space);
    CHECK(!w.loop->isChecked() && w.sound.playing());
    w.stop();w.loop->click();w.roll->setFocus();pump();
    tap(w.play,w.play->rect().center());pump();
    CHECK(w.sound.playing() && w.play->symbol==G::Pause);
    auto* focus=QApplication::focusWidget();CHECK(focus);
    key(*focus,Qt::Key_Space);pump();
    CHECK(!w.sound.playing() && w.play->symbol==G::Play);
    w.stop();w.roll->setFocus();pump();
    std::puts("Keyboard: Tab focus, Loop Space/Enter, Play click then Space and accessible names passed.");
    const auto normal=w.prefs;
    auto other=normal;
    for(auto theme:{Theme::Graphite,Theme::Midnight,Theme::Olive}){
        other.theme=theme;w.applyPreferences(other);pump();
        const QString name=theme==Theme::Graphite?"Graphite":theme==Theme::Olive?"Olive":"Midnight";
        leave(w.loop);CHECK(panel(name));
        const auto idle=w.loop->grab().toImage();
        const auto point=w.loop->rect().center();
        enter(w.loop,point);CHECK(w.loop->underMouse());
        CHECK(panel(name+"-Hover"));
        const auto hover=w.loop->grab().toImage();CHECK(idle!=hover);
        sendMouse(w.loop,point,QEvent::MouseButtonPress);pump();
        CHECK(w.loop->isDown() && w.loop->grab().toImage()!=hover);
        CHECK(panel(name+"-Pressed"));
        sendMouse(w.loop,{-7,-7},QEvent::MouseButtonRelease);leave(w.loop);
        CHECK(w.loop->isChecked() && !w.loop->isDown());
        w.play->setFocus(Qt::MouseFocusReason);key(*w.play,Qt::Key_Tab);pump();
        CHECK(w.loop->hasFocus() && w.loop->grab().toImage()!=idle);
        CHECK(panel(name+"-Focus"));
        w.roll->setFocus();pump();
        w.scaleMode->setCurrentIndex(0);w.scaleMode->activated(0);pump();
        CHECK(!w.scaleSnap->isEnabled() && !w.song.scaleSnap);
        tap(w.scaleSnap,w.scaleSnap->rect().center());
        CHECK(!w.song.scaleSnap && panel(name+"-Disabled"));
        w.undo();CHECK(w.scaleSnap->isEnabled() && w.song.scaleSnap);
    }
    w.applyPreferences(normal);
    w.resize(911,512);pump();CHECK(!targets(w));CHECK(snap("Compact"));
    std::printf("Compact window %d x %d at %.2fx\n",w.width(),w.height(),w.devicePixelRatioF());
    if(w.touchMenu->isVisible()){
        auto* first=w.findChild<QToolButton*>("start");CHECK(first);
        first->setFocus(Qt::MouseFocusReason);
        key(*first,Qt::Key_Backtab,Qt::ShiftModifier);
        CHECK(w.touchMenu->hasFocus());
        bool opened=false;
        QTimer::singleShot(0,w.touchMenu,[&]{
            auto* menu=w.touchMenu->menu();
            opened=menu->isVisible() && menu==QApplication::activePopupWidget();
            menu->close();
        });
        key(*w.touchMenu,Qt::Key_Return);pump();CHECK(opened && !QApplication::activePopupWidget());
        w.window()->activateWindow();w.roll->setFocus();pump();
    }
    w.resize(960,540);pump();CHECK(!targets(w));CHECK(snap("Compact-960"));
    other=normal;other.touch=true;w.applyPreferences(other);pump();
    CHECK(snap("Touch"));CHECK(!touch(w));
    w.applyPreferences(normal);w.resize(1440,900);pump();
    CHECK(!pointers(w));
    CHECK(QApplication::overrideCursor()==nullptr);
    return 0;
}
}
