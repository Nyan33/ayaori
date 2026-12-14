// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "src/devices/ui/insert_list.hpp"
#include <QDir>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPointer>
#include <QScreen>
#include <QScrollArea>
#include <QSpinBox>
#include <QTemporaryDir>

namespace ui {
int fxWindowsSmoke(const QString& dir){
    using workflow::pump;
    using workflow::effectDialog;
    using devices::Master;
    using devices::Delay;
    using devices::Equalizer;
    using devices::Neptunia;
    using devices::ui::InsertList;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QScrollArea viewport;
    auto owner=std::make_unique<Window>(true,tmp.filePath("preferences.json"),tmp.path());
    auto& w=*owner;
    w.load(demo());
    const QSize desktop(1440,900);
    w.resize(desktop);w.move(0,0);w.show();w.activateWindow();pump();
    if(w.size()!=desktop || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(desktop);w.show();viewport.show();viewport.activateWindow();pump();
    }
    CHECK(w.size()==desktop);
    key(w,Qt::Key_F9);pump();
    auto* rack=dynamic_cast<devices::DeviceRack*>(w.mixer->findChild<QWidget*>("deviceRack"));
    CHECK(w.mode==View::Mixer && rack && rack->isVisible());
    auto* list=dynamic_cast<InsertList*>(rack->findChild<QWidget*>("insertList"));
    CHECK(list);
    auto focus=[&]{w.window()->activateWindow();list->setFocus();pump();};
    auto channel=[&](int bus){
        auto* button=w.mixer->findChild<QWidget*>("bus"+QString::number(bus));
        if(!button || !button->isVisible())return false;
        w.window()->activateWindow();pump();
        tap(button,button->rect().center());pump();
        return rack->selectedBus()==bus;
    };
    auto point=[&](int id,InsertList::Part part=InsertList::Name){return list->bounds(id,part).center();};
    auto open=[&](int id)->QDialog*{
        focus();
        if(!list->isVisible() || list->bounds(id,InsertList::Name).isEmpty())return nullptr;
        tap(list,point(id));pump();
        return effectDialog(w,rack->selectedBus(),id);
    };
    auto step=[&](QDialog* panel,QString keyName,int count=1){
        auto* dial=panel->findChild<QWidget*>(keyName);
        if(!dial || !dial->isVisible() || !dial->isEnabled())return false;
        panel->activateWindow();dial->setFocus();pump();
        for(int i=0;i<count;++i)key(*dial,Qt::Key_Up);
        pump();return true;
    };
    // IDs start at 1 on each bus. The two #1s and the two delays on
    // the same bus must all stay distinct even after a reorder.
    QPointer<QDialog> trackDelay,trackEq,trackVoice;
    for(const int bus:{1,Master}){
        CHECK(channel(bus));
        auto& fx=w.song.rack.bus[bus];
        CHECK(fx.count==0);
        auto* add=rack->findChild<QAbstractButton*>(bus==Master?"nextInsert":"addFx");
        for(const auto* type:{"delay","eq","neptunia","delay"}){
            if(QString::fromLatin1(type)=="neptunia"){
                // Only legacy projects carry this processor in their rack.
                w.edit([&]{fx.insert(fx.count,devices::Fx::Neptunia);});
                w.mixer->inspect(bus,3);w.editEffect(bus,3);pump();
            }else CHECK(workflow::choose(w,add,type));
            if(auto* voice=effectDialog(w,bus,3)){
                voice->close();pump();
            }
        }
        CHECK(fx.count==4 && list->isVisible() && !rack->findChild<QWidget*>("feedback"));
        const auto initial=w.effectEditors.size();
        CHECK(initial==(bus==Master?3:0));
        CHECK(!rack->findChild<QWidget*>("filterType") && !rack->findChild<QWidget*>("neptuniaEditor"));
        // Neighboring controls, selection, canceled clicks and reorder
        // must never be treated as an editor gesture.
        focus();
        tap(list,point(1,InsertList::Power));CHECK(!fx.find(1)->enabled());
        tap(list,point(1,InsertList::Power));CHECK(fx.find(1)->enabled());
        auto mix=point(1,InsertList::Mix);
        mix.setX(list->bounds(1,InsertList::Mix).left()+2);
        drag(list,mix,mix+QPoint(0,38));CHECK(fx.find(1)->mix==62);
        tap(list,point(1,InsertList::Grip));CHECK(rack->selectedInsert()==1);
        key(*list,Qt::Key_Down);CHECK(rack->selectedInsert()==2);
        sendMouse(list,point(1),QEvent::MouseButtonPress);
        sendMouse(list,point(2),QEvent::MouseButtonRelease);
        tap(list,point(2),Qt::RightButton);
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        CHECK(menu);menu->close();pump();focus();
        drag(list,point(1),point(4));pump();
        CHECK(fx.index(1)==3 && fx.index(4)==2 && w.effectEditors.size()==initial);
        drag(list,point(1),point(2));pump();
        CHECK(fx.index(1)==0 && w.effectEditors.size()==initial);
        std::printf("Bus %d: bypass, mix label, grip, arrow, right-click, canceled click and reorder: no editor\n",bus);
        auto* delay=open(1);
        CHECK(delay && !delay->isModal() && delay->isWindow() && !QApplication::activeModalWidget());
        CHECK(!delay->findChild<QWidget*>("insertList")->isVisible());
        CHECK(delay->windowTitle().contains("#1") && w.sound.editorMetersWanted.load());
        delay->showMinimized();pump();
        CHECK(open(1)==delay && !delay->isMinimized() && w.effectEditors.size()==initial+1);
        CHECK(QApplication::activeWindow()==delay);
        auto* eq=open(2);
        auto* voice=open(3);
        CHECK(eq && voice && eq!=delay && voice!=eq && eq->isWindow() && voice->isWindow());
        CHECK(!eq->isModal() && !voice->isModal() && !QApplication::activeModalWidget());
        CHECK(w.effectEditors.size()==initial+3 && open(2)==eq && open(3)==voice);
        CHECK(w.effectEditors.size()==initial+3);
        CHECK(step(delay,"feedback",bus==Master?3:2) && fx.get<Delay>(1).feedback>28);
        CHECK(fx.get<Delay>(4).feedback==28);
        auto* band=eq->findChild<QWidget*>("band4");
        CHECK(band && band->isVisible());tap(band,band->rect().center());pump();
        CHECK(step(eq,"eqGain4",bus==Master?4:2) && fx.get<Equalizer>(2).bands[3].gainDb10>0);
        auto* port=voice->findChild<QSpinBox*>("neptuniaPort");
        CHECK(port && port->isVisible());
        const int route=bus==Master?24:17;
        port->setValue(route);pump();
        CHECK(fx.get<Neptunia>(3).port==route);
        focus();
        tap(list,point(1,InsertList::Power));pump();
        CHECK(delay->windowTitle().contains("Bypass"));
        tap(list,point(1,InsertList::Power));pump();
        CHECK(!delay->windowTitle().contains("Bypass") && w.effectEditors.size()==initial+3);
        const int feedback=fx.get<Delay>(1).feedback;
        drag(list,point(1),point(4));pump();
        CHECK(fx.index(1)==3 && effectDialog(w,bus,1)==delay && open(1)==delay);
        CHECK(step(delay,"feedback") && fx.get<Delay>(1).feedback>feedback && fx.get<Delay>(4).feedback==28);
        key(*delay,Qt::Key_Z,Qt::ControlModifier);pump();
        CHECK(fx.get<Delay>(1).feedback==feedback && fx.index(1)==3 && effectDialog(w,bus,1)==delay);
        key(*delay,Qt::Key_Y,Qt::ControlModifier);pump();
        CHECK(fx.get<Delay>(1).feedback>feedback && fx.index(1)==3);
        if(bus==1){
            trackDelay=delay;trackEq=eq;trackVoice=voice;
            w.edit([&]{w.song.tracks[1].name="Low end";});pump();
            CHECK(delay->windowTitle().contains("Low end") && voice->windowTitle().contains("Low end"));
        }else{
            CHECK(delay!=trackDelay && eq!=trackEq && voice!=trackVoice);
            CHECK(trackDelay && trackEq && trackVoice && trackDelay->isVisible());
            auto& first=w.song.rack.bus[1];
            CHECK(first.get<Neptunia>(3).port==17 && first.get<Delay>(1).feedback!=fx.get<Delay>(1).feedback);
            CHECK(first.get<Equalizer>(2).bands[3].gainDb10!=fx.get<Equalizer>(2).bands[3].gainDb10);
        }
        std::printf("Bus %d: Delay, EQ, Neptunia nonmodal; minimized -> same focused editor; moves retain ID, Ctrl+Z/Y passed\n",bus);
    }
    CHECK(w.effectEditors.size()==6 && channel(1));
    focus();
    auto project=QDir(dir).absoluteFilePath("FX-Windows.ayaori");
    CHECK(w.saveAs(project));
    auto saved=std::make_unique<Song>(w.song);
    CHECK(readSong(pathOf(project))==*saved);
    // Deleting an instance disposes only its own window. Undo restores
    // the processor, not a stale widget with a draft from the old row.
    CHECK(rack->selectInsert(2));pump();focus();
    key(*list,Qt::Key_Delete);pump();
    auto& fx=w.song.rack.bus[1];
    CHECK(!fx.find(2) && !trackEq && trackDelay && trackVoice && effectDialog(w,Master,2));
    CHECK(w.effectEditors.size()==5 && w.sound.editorMetersWanted.load());
    key(w,Qt::Key_Z,Qt::ControlModifier);pump();
    CHECK(w.song==*saved && !effectDialog(w,1,2) && w.effectEditors.size()==5);
    trackEq=open(2);CHECK(trackEq && w.effectEditors.size()==6);
    focus();key(w,Qt::Key_Y,Qt::ControlModifier);pump();
    CHECK(!trackEq && !fx.find(2) && w.effectEditors.size()==5);
    key(w,Qt::Key_Z,Qt::ControlModifier);pump();CHECK(w.song==*saved);
    // Even replacing a delay with another delay must retire the old ID.
    focus();tap(list,point(1,InsertList::Menu));
    auto* popup=qobject_cast<QMenu*>(QApplication::activePopupWidget());
    CHECK(popup);
    auto* replace=popup->findChild<QAction*>("fxReplace");
    CHECK(replace);popup->close();replace->trigger();pump();
    CHECK(workflow::selectMixerTool("delay"));
    CHECK(!fx.find(1) && fx.find(5) && fx.get<Delay>(5).feedback==28 && !trackDelay);
    CHECK(trackVoice && effectDialog(w,Master,1) && w.effectEditors.size()==4);
    QPointer<QDialog> replacement=open(5);
    CHECK(replacement);
    key(*replacement,Qt::Key_Z,Qt::ControlModifier);pump();
    CHECK(!replacement && fx.find(1) && !fx.find(5) && w.song==*saved);
    CHECK(!effectDialog(w,1,1) && effectDialog(w,Master,1));
    std::puts("Delete, Undo, Redo, same-kind Replace, in-editor Undo and bus-local ID retirement passed");
    w.openFile(project);pump();
    CHECK(w.song==*saved && w.effectEditors.isEmpty() && !w.sound.editorMetersWanted.load() && !trackVoice);
    w.window()->activateWindow();w.setFocus();pump();
    key(w,Qt::Key_F9);pump();CHECK(channel(1));
    auto* fxView=rack->findChild<QWidget*>("fxView");CHECK(fxView && fxView->isVisible());
    tap(fxView,fxView->rect().center());pump();
    auto* restored=open(3);
    CHECK(restored && restored->findChild<QSpinBox*>("neptuniaPort")->value()==17);
    restored->close();pump();
    CHECK(w.effectEditors.isEmpty() && !w.sound.editorMetersWanted.load());
    const bool fullDesktop=w.isWindow() && w.screen()->availableGeometry().contains(w.geometry()) && w.width()==1440;
    if(fullDesktop){
        // Exercise the opposite order too. Opening the second slot must
        // not move the first editor or hide the insert list.
        auto* eqFirst=open(2);CHECK(eqFirst);
        const auto firstPosition=eqFirst->pos();
        auto* delaySecond=open(1);CHECK(delaySecond);
        const QRect chain(list->mapToGlobal(QPoint()),list->size());
        CHECK(eqFirst->pos()==firstPosition && !eqFirst->geometry().intersects(delaySecond->geometry()));
        CHECK(!chain.intersects(eqFirst->geometry()) && !chain.intersects(delaySecond->geometry()));
        eqFirst->close();delaySecond->close();pump();
        CHECK(w.effectEditors.isEmpty());
    }
    // Real audio through the reopened project; direct captures of the
    // running Qt widgets. Never read a physical desktop in this test.
    auto* echo=open(1);
    auto* equalizer=open(2);
    CHECK(echo && equalizer);
    CHECK(w.sound.start());
    std::array<float,1024> audio{};
    auto advance=[&]{
        for(int i=0;i<32;++i){
            w.sound.pull(audio.data(),512);
            if(i%3==2)w.refresh();
        }
        w.refresh();pump();pump();
    };
    auto capture=[&](QString name){
        if(!w.isWindow() || QGuiApplication::platformName()!="offscreen" ||
           w.devicePixelRatioF()!=1.)return true;
        const auto origin=w.mapToGlobal(QPoint());
        w.repaint();pump();pump();
        return w.screen()->grabWindow(0,origin.x(),origin.y(),w.width(),w.height()).save(dir+"/"+name+".png");
    };
    const auto initialPosition=echo->pos();
    if(fullDesktop){
        const QRect chain(list->mapToGlobal(QPoint()),list->size());
        CHECK(!equalizer->geometry().intersects(echo->geometry()));
        CHECK(!chain.intersects(equalizer->geometry()) && !chain.intersects(echo->geometry()));
    }
    CHECK(open(1)==echo && echo->pos()==initialPosition);
    advance();advance();advance();
    CHECK(w.sound.playing() && w.mixer->peak(1,0)>0 && w.mixer->peak(Master,1)>0);
    auto meter=[](QDialog* window)->devices::ui::MiniMeter*{
        for(auto* widget:window->findChildren<QWidget*>())
            if(auto* level=dynamic_cast<devices::ui::MiniMeter*>(widget))return level;
        return nullptr;
    };
    auto* green=meter(echo);
    CHECK(green && green->levels.left>0.f && meter(equalizer) && meter(equalizer)->levels.left>0.f);
    const float peak=green->levels.left;
    w.refresh();pump();CHECK(green->levels.left==peak);
    CHECK(capture("Mixer-with-editors"));
    CHECK(w.grab().save(dir+"/Mixer.png") && echo->grab().save(dir+"/Delay.png"));
    CHECK(equalizer->grab().save(dir+"/EQ.png"));
    echo->close();pump();advance();
    CHECK(w.effectEditors.size()==1 && w.sound.editorMetersWanted.load());
    CHECK(capture("Mixer-with-EQ"));
    equalizer->close();pump();
    CHECK(channel(Master));
    auto* voice=open(3);
    CHECK(voice && voice->findChild<QSpinBox*>("neptuniaPort")->value()==24);
    advance();
    CHECK(capture("Master-with-Neptunia"));
    CHECK(voice->grab().save(dir+"/Neptunia.png"));
    focus();key(w,Qt::Key_F7);pump();
    CHECK(w.mode!=View::Mixer && voice->isVisible());
    advance();
    CHECK(w.sound.playing() && w.sound.editorMetersWanted.load());
    voice->close();pump();
    CHECK(w.effectEditors.isEmpty() && !w.sound.editorMetersWanted.load());
    w.stop();w.window()->activateWindow();w.setFocus();pump();
    key(w,Qt::Key_F9);pump();CHECK(channel(1));
    CHECK(w.song==*saved);
    // Each remaining native processor also has a functioning top-level
    // control surface. The host does not pretend an external GUI exists.
    auto* add=rack->findChild<QAbstractButton*>("addFx");
    for(const auto* name:{"utility","room","comp","limiter"}){
        CHECK(workflow::choose(w,add,name));
        auto* dialog=open(rack->selectedInsert());
        CHECK(dialog && dialog->isWindow() && !dialog->isModal());
        auto* power=dialog->findChild<QWidget*>("devicePower");
        CHECK(power && power->isVisible());
        tap(power,power->rect().center());pump();
        CHECK(!fx.find(rack->selectedInsert())->enabled());
        dialog->close();pump();CHECK(w.effectEditors.isEmpty());
    }
    std::puts("Seven native FX window types, project round-trip, project-scoped cleanup and meter lifecycle passed");
    return 0;
}
} // namespace ui
