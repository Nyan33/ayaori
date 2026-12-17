// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "src/devices/ui/insert_list.hpp"
#include "export.hpp"
#include <QContextMenuEvent>
#include <QDir>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTemporaryDir>
#include <array>
#include <cmath>

namespace ui {
int mixerSmoke(const QString& dir){
    using namespace workflow;
    using devices::Master;
    using devices::FirstBus;
    using devices::ui::InsertList;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QScrollArea viewport;
    auto owner=std::make_unique<Window>(true,tmp.filePath("studio.json"),tmp.path());
    auto& w=*owner;
    const auto desktop=QSize(1440,900);
    w.resize(desktop);w.show();w.activateWindow();pump();
    if(w.size()!=desktop || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(desktop);w.show();viewport.show();viewport.activateWindow();pump();
    }
    const auto focus=[&]{w.window()->activateWindow();w.setFocus();pump();};
    const auto widget=[&](QString id){return w.mixer->findChild<QWidget*>(id);};
    const auto click=[&](QString id){
        auto* b=widget(id);
        if(b && viewport.widget())viewport.ensureWidgetVisible(b);
        if(!b || !b->isEnabled() || !b->isVisible() || b->visibleRegion().isEmpty())return false;
        tap(b,b->rect().center());pump();return true;
    };
    const auto popup=[&](QString name)->QMenu*{
        auto* t=widget(name);
        if(t && viewport.widget())viewport.ensureWidgetVisible(t);
        if(!t || !t->isVisible() || !t->isEnabled())return nullptr;
        const auto center=t->rect().center();
        QContextMenuEvent e(QContextMenuEvent::Mouse,center,t->mapToGlobal(center));
        QApplication::sendEvent(t,&e);pump();
        return qobject_cast<QMenu*>(QApplication::activePopupWidget());
    };
    const auto action=[&](QMenu* menu,QString id){
        if(!menu)return false;
        auto* a=menu->findChild<QAction*>(id);
        if(!a || !a->isEnabled())return false;
        // A menu may be destroyed on entering a modal rename/delete
        // dialog. Never send a release to a stale popup.
        QPointer<QMenu> guard=menu;
        menu->setActiveAction(a);
        QKeyEvent press(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(menu,&press);
        if(guard){
            QKeyEvent release(QEvent::KeyRelease,Qt::Key_Return,Qt::NoModifier);
            QApplication::sendEvent(menu,&release);
        }
        pump();focus();
        return true;
    };
    auto input=[&](QString text){
        QTimer::singleShot(0,&w,[text]{
            if(auto* d=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
                d->setTextValue(text);d->accept();
            }
        });
    };
    // Empty session: Master only, no ghost instruments or preinstalled plug-ins.
    CHECK(w.song.trackCount()==0);
    focus();key(w,Qt::Key_Tab);pump();
    CHECK(w.mode==View::Mixer);CHECK(widget("bus16")->isVisible());CHECK(!widget("mixerBank")->isVisible());
    CHECK(!widget("tab_instrument")->isVisible() && widget("mixerAddPlugin")->isVisible());
    CHECK(w.grab().save(dir+"/Blank.png"));
    // Pick a real gap, not just the first append button. No placeholder
    // processor may enter the chain, and the header must open this slot.
    std::array<QAbstractButton*,10> vacancies{};
    for(auto* child:w.mixer->findChildren<QAbstractButton*>()){
        const auto row=child->property("fxRow");
        if(!row.isValid() || !child->isVisible())continue;
        CHECK(row.toInt()>=0 && row.toInt()<10 && !vacancies[row.toInt()]);
        vacancies[row.toInt()]=child;
    }
    for(auto* slot:vacancies)CHECK(slot && slot->isEnabled() && slot->accessibleName().contains("Add effect"));
    const auto rowHeight=vacancies[6]->height();
    tap(vacancies[6],vacancies[6]->rect().center());pump();
    CHECK(selectMixerTool("delay"));focus();
    const auto& blankFx=w.song.rack.bus[Master];
    CHECK(blankFx.count==1 && blankFx.row(0)==6);
    auto* sparse=dynamic_cast<InsertList*>(widget("insertList"));CHECK(sparse);
    const int firstId=blankFx.entries[0].id;
    tap(sparse,sparse->bounds(firstId,InsertList::Name).center());pump();
    auto* panel=effectDialog(w,Master,firstId);CHECK(panel && panel->isWindow() && !panel->isModal());
    panel->close();pump();focus();
    drag(sparse,sparse->bounds(firstId,InsertList::Grip).center(),QPoint(28,rowHeight+rowHeight/2));
    CHECK(blankFx.row(0)==1 && blankFx.find(firstId));
    w.undo();CHECK(blankFx.row(0)==6);
    w.undo();CHECK(!blankFx.count);focus();
    key(w,Qt::Key_Tab);CHECK(w.mode==View::Arrange);
    // Tab on an input field or transport button remains focus navigation.
    w.tempo->setFocus();pump();key(*w.tempo,Qt::Key_Tab);CHECK(w.mode==View::Arrange);
    w.play->setFocus();pump();key(*w.play,Qt::Key_Tab);CHECK(w.mode==View::Arrange);
    // Send Tab to the actual focused child, not artificially to Studio.
    // A pressed channel header and a master fader both own keyboard focus.
    for(const auto* name:{"bus16","gain16"}){
        focus();key(w,Qt::Key_Tab);pump();CHECK(w.mode==View::Mixer);
        auto* child=widget(name);CHECK(child && child->isVisible());
        child->setFocus(Qt::MouseFocusReason);pump();CHECK(child->hasFocus());
        QKeyEvent repeat(QEvent::KeyPress,Qt::Key_Tab,Qt::NoModifier,{},true);
        QApplication::sendEvent(child,&repeat);CHECK(w.mode==View::Mixer);
        key(*child,Qt::Key_Tab);CHECK(w.mode==View::Arrange);
    }
    focus();key(w,Qt::Key_Tab);pump();
    auto* header=widget("bus16");CHECK(header);
    header->setFocus(Qt::TabFocusReason);pump();key(*header,Qt::Key_Tab);
    CHECK(w.mode==View::Mixer && !header->hasFocus());
    {
        QLineEdit field(w.mixer);field.show();field.setFocus(Qt::MouseFocusReason);pump();
        CHECK(field.hasFocus());key(field,Qt::Key_Tab);CHECK(w.mode==View::Mixer);
    }
    {
        QDialog dialog(w.mixer);
        QPushButton child("Child",&dialog);
        dialog.show();dialog.activateWindow();child.setFocus(Qt::MouseFocusReason);pump();
        key(child,Qt::Key_Tab);CHECK(w.mode==View::Mixer);
    }
    focus();key(w,Qt::Key_Tab);CHECK(w.mode==View::Arrange);
    // An existing offline session is a real fixture, not a way to install
    // old instruments from the catalog.
    auto fixture=std::make_unique<Song>(demo());
    fixture->tracks[0].name="Drums";fixture->tracks[1].name="Instrumental";fixture->tracks[2].name="Lead";
    const auto file=tmp.filePath("Bands.ayaori");
    saveSong(*fixture,pathOf(file));w.openFile(file);focus();
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano);
    w.roll->setFocus(Qt::MouseFocusReason);key(*w.roll,Qt::Key_Tab);CHECK(w.mode==View::Mixer);
    focus();key(w,Qt::Key_Tab);CHECK(w.mode==View::Piano);
    key(w,Qt::Key_F9);pump();CHECK(w.mode==View::Mixer);
    // Legacy Lead: inspecting the source must neither create a SoundFont
    // nor change the rendered stem. Always name the actual target in the
    // inspector when there is room for the Master and only a few strips.
    const auto lead=[&](QString name){
        const auto out=pathOf(tmp.filePath(name+".wav"));
        ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.source=Bus::Lead;
        exportSong(w.song,out,spec);return readWav(out);
    };
    const auto initial=lead("before");
    CHECK(initial && std::any_of(initial->pcm.begin(),initial->pcm.end(),[](auto n){return n!=0;}));
    w.resize(920,540);pump();pump();CHECK(click("bus2"));
    auto* label=w.mixer->findChild<QLabel*>("fxChannelTitle");CHECK(label && label->isVisible());
    CHECK(label->text().contains("Lead") && label->accessibleDescription()=="Lead" && widget("gain2")->isVisible());
    CHECK(widget("gain2")->accessibleName()=="Lead gain" && widget("gain16")->accessibleName()=="Master gain");
    CHECK(!widget("tab_instrument")->isVisible() && !widget("devicePower"));
    CHECK(w.grab().save(dir+"/Lead-920.png"));
    auto* leadHead=widget("bus2");
    sendMouse(leadHead,leadHead->rect().center(),QEvent::MouseButtonDblClick);pump();
    auto* opened=w.findChild<QDialog*>("trackSource");CHECK(opened && opened->isVisible());
    CHECK(!opened->findChild<QWidget*>("sourcePreset") && !opened->findChild<QWidget*>("devicePower"));
    opened->close();pump();focus();
    const auto after=lead("after");CHECK(after && initial->pcm==after->pcm);
    CHECK(click("bus0") && !widget("tab_instrument")->isVisible());
    CHECK(label->text().contains("Drums") && widget("gain0")->accessibleName()=="Drums gain");
    CHECK(w.grab().save(dir+"/Drums-920.png"));
    auto* head=widget("bus0");
    sendMouse(head,head->rect().center(),QEvent::MouseButtonDblClick);pump();
    auto* kit=w.findChild<QDialog*>("trackSource");
    CHECK(kit && kit->isWindow() && kit->isVisible());
    for(int midi:{36,38,42}){
        auto* pad=kit->findChild<QPushButton*>("audition"+QString::number(midi));
        CHECK(pad && pad->isVisible());tap(pad,pad->rect().center());
        std::array<float,1024> sound{};w.sound.pull(sound.data(),512);w.sound.collect();
        CHECK(std::any_of(sound.begin(),sound.end(),[](float f){return std::abs(f)>.0001f;}));
        const auto expected=devices::Cue(w.song,0,midi,100).audio;
        CHECK(expected.size()>=sound.size() && std::equal(sound.begin(),sound.end(),expected.begin()));
    }
    CHECK(kit->grab().save(dir+"/Drums.png"));
    kit->close();pump();w.sound.stopAudition();focus();
    CHECK(w.song==*fixture && !w.song.rack.instruments[0].font);
    w.resize(desktop);pump();
    w.edit([&]{w.song.tracks[2].name="Vocals";});pump();
    input("Group");CHECK(click("addMixerBus"));focus();
    auto& r=w.song.rack.routing;
    CHECK(r.exists(FirstBus) && r.groups[0].name=="Group" && r.feeds(FirstBus,Master));
    auto* rename=popup("bus17");CHECK(rename);
    input("Pre-Master");CHECK(action(rename,"renameMixerBus"));
    CHECK(r.groups[0].name=="Pre-Master");
    CHECK(action(popup("bus17"),"pinMixerBus") && r.groups[0].pinned);
    CHECK(widget("mixerDock")->isVisible() && widget("mixerDock")->isAncestorOf(widget("bus17")));
    for(const int track:{0,1,2}){
        CHECK(click("bus"+QString::number(track)));
        CHECK(r.feeds(track,Master));
        if(track==1){
            CHECK(click("mixerJack16") && !r.outputs[track]);
            CHECK(widget("mixerRoute")->accessibleName().contains("No output"));
            w.undo();CHECK(r.feeds(track,Master));
            CHECK(click("mixerJack17") && r.feeds(track,Master) && r.feeds(track,FirstBus));
            CHECK(w.grab().save(dir+"/Parallel.png"));
        }
        CHECK(action(popup("mixerJack17"),"mixerOnly17"));
        CHECK(!r.feeds(track,Master) && r.feeds(track,FirstBus));
    }
    CHECK(click("bus17"));
    auto* add=w.mixer->findChild<QAbstractButton*>("nextInsert");
    CHECK(add && add->isVisible() && widget("mixerAddPlugin")->isVisible());
    CHECK(choose(w,add,"utility") && choose(w,add,"eq"));
    CHECK(w.song.rack.bus[FirstBus].count==2);
    auto* list=dynamic_cast<InsertList*>(widget("insertList"));CHECK(list);
    tap(list,list->bounds(1,InsertList::Name).center());pump();
    QPointer<QDialog> utility=effectDialog(w,FirstBus,1);
    CHECK(utility && utility->isWindow() && !utility->isModal() && utility->windowFlags().testFlag(Qt::WindowCloseButtonHint));
    auto* power=utility->findChild<QWidget*>("devicePower");CHECK(power);
    tap(power,power->rect().center());pump();CHECK(!w.song.rack.bus[FirstBus].find(1)->enabled());
    utility->close();pump();focus();CHECK(!utility);
    CHECK(click("mute17") && r.groups[0].mute);w.undo();CHECK(!r.groups[0].mute);
    auto* fader=widget("gain17");CHECK(fader);
    auto origin=QPoint(fader->width()/2,40);
    drag(fader,origin,origin+QPoint(0,42));
    CHECK(r.groups[0].gain>0 && r.groups[0].gain<100);
    auto mixerGain=r.groups[0].gain;
    w.undo();CHECK(r.groups[0].gain==100);w.undo(true);CHECK(r.groups[0].gain==mixerGain);
    auto* pan=widget("balance17");drag(pan,pan->rect().center(),pan->rect().center()-QPoint(0,15));
    CHECK(r.groups[0].pan>50);
    CHECK(click("bus16") && choose(w,add,"limiter"));
    CHECK(w.song.rack.bus[Master].count==1);
    auto* masterPan=widget("balance16");key(*masterPan,Qt::Key_Left);CHECK(r.masterPan==49);
    CHECK(click("bus1"));
    const auto project=tmp.filePath("Pre-Master.ayaori");
    const auto saved=std::make_unique<Song>(w.song);CHECK(w.saveAs(project));
    w.newProject();pump();CHECK(!r.exists(FirstBus));w.openFile(project);pump();CHECK(w.song==*saved);
    focus();key(w,Qt::Key_F9);pump();CHECK(click("bus1"));
    CHECK(!widget("tab_instrument")->isVisible() && widget("mixerAddPlugin")->isVisible());
    CHECK(widget("fxChannelTitle")->accessibleName().contains("Instrumental"));
    const auto out=pathOf(tmp.filePath("Mix.wav"));
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=PPQ;
    exportSong(w.song,out,spec);auto audio=readWav(out);CHECK(audio && !audio->pcm.empty());
    w.stop();w.sound.loop(false);w.sound.collect();w.seek(0);
    CHECK(w.sound.start());
    bool heard=false;std::array<float,512> live{};
    for(int pos=0;pos<int(audio->pcm.size())/2;pos+=227){
        const int n=std::min(227,int(audio->pcm.size())/2-pos);
        w.sound.pull(live.data(),n);
        for(int i=0;i<n*2;++i){
            const auto v=quantize(live[i]);heard|=std::abs(v)>256;
            CHECK(std::abs(v-audio->pcm[2*pos+i])<=1);
        }
        if(!(pos%3))w.refresh();
    }
    w.refresh();pump();CHECK(heard && w.mixer->peak(FirstBus,0)>0 && w.mixer->peak(Master,1)>0);
    CHECK(w.grab().save(dir+"/Routing.png"));
    CHECK(click("bus17"));CHECK(w.sound.monitor.focus.load()==FirstBus);
    auto* scope=widget("emptyMasterMonitor");CHECK(scope && scope->isVisible());
    const auto empty=scope->grab().toImage();
    bool distinct=false;
    w.seek(0);
    for(int i=0;i<20;i++){
        auto& feed=w.sound.monitor;
        const auto cursor=feed.head.load();w.sound.pull(live.data(),256);
        CHECK(feed.head.load()==cursor+1);
        const auto& packet=feed.buffer[cursor%Monitor::Slots];
        CHECK(packet.bus==FirstBus && packet.frames==256);
        if(!std::equal(live.begin(),live.end(),packet.samples))distinct=true;
        if(i%4==3)w.refresh();
    }
    pump();
    CHECK(distinct && empty!=scope->grab().toImage());
    CHECK(w.grab().save(dir+"/Submix.png"));
    w.stop();
    // Submix sends can cascade; their reverse links must not create feedback.
    input("Parallel");CHECK(click("addMixerBus"));focus();
    CHECK(r.exists(FirstBus+1) && click("mixerJack17"));
    CHECK(r.feeds(FirstBus+1,FirstBus));
    CHECK(click("bus17") && !widget("mixerJack18")->isEnabled());
    CHECK(click("mixerRoute"));
    auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());CHECK(menu);
    auto* feedback=menu->findChild<QAction*>("mixerOnly18");CHECK(feedback && !feedback->isEnabled());
    menu->close();pump();focus();
    CHECK(click("bus17"));
    tap(list,list->bounds(1,InsertList::Name).center());pump();
    utility=effectDialog(w,FirstBus,1);CHECK(utility);
    focus();
    auto* commands=popup("bus17");CHECK(commands);
    QTimer::singleShot(0,&w,[]{
        if(auto* d=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))
            d->button(QMessageBox::Yes)->click();
    });
    CHECK(action(commands,"removeMixerBus"));
    CHECK(!r.exists(FirstBus) && !r.outputs[0] && !r.outputs[1] && !utility);
    CHECK(w.mixer->selectedBus()==Master);CHECK(!widget("bus17")->isVisible());
    // Reuse the same storage slot immediately, without restoring stale
    // sends, pin state, inserts or the disposed effect editor.
    input("Stem");CHECK(click("addMixerBus"));focus();
    CHECK(r.groups.front().name=="Stem" && !r.groups.front().pinned);
    CHECK(!r.outputs[0] && !r.outputs[1] && !w.song.rack.bus[FirstBus].count && !utility);
    CHECK(widget("mixerBank")->isAncestorOf(widget("bus17")) && widget("bus17")->isVisible());
    w.undo();CHECK(!r.exists(FirstBus));pump();pump();CHECK(!widget("bus17")->isVisible());
    w.undo(true);pump();CHECK(r.groups.front().name=="Stem" && widget("bus17")->isVisible());
    w.window()->showMinimized();pump();
    w.undo();CHECK(!r.exists(FirstBus));pump();
    w.window()->showNormal();focus();pump();CHECK(!widget("bus17")->isVisible());
    w.undo();pump();CHECK(r.exists(FirstBus) && r.outputs[0] && w.song.rack.bus[FirstBus].count==2);
    CHECK(widget("mixerDock")->isAncestorOf(widget("bus17")) && widget("bus17")->isVisible());
    w.undo(true);CHECK(!r.exists(FirstBus));CHECK(!widget("bus17")->isVisible());
    for(int i=0;i<5;i++)pump();
    CHECK(!widget("bus17")->isVisible());
    w.undo();pump();CHECK(widget("bus17")->isVisible());
    w.undo();w.undo();pump();CHECK(w.song==*saved);
    // Both the fixed M and a pinned pre-master remain reachable on a
    // narrow screen. A long bank scroll cannot cover a fixed socket.
    CHECK(click("bus1"));
    w.resize(920,540);pump();pump();
    CHECK(widget("bus16")->isVisible() && widget("bus17")->isVisible() && widget("bus1")->isVisible());
    CHECK(widget("mixerJack16")->isVisible() && widget("mixerJack17")->isVisible());
    w.seek(0);CHECK(w.sound.start());
    for(int i=0;i<20;i++){w.sound.pull(live.data(),256);if(i%4==3)w.refresh();}
    pump();
    CHECK(w.grab().save(dir+"/Compact.png"));
    auto touch=w.prefs;touch.touch=true;w.applyPreferences(touch);w.resize(820,512);pump();pump();
    CHECK(widget("mixerJack16")->width()==44 && widget("mixerJack16")->height()==44);
    CHECK(widget("bus16")->isVisible() && widget("bus17")->isVisible());
    CHECK(widget("mixerJack16")->mapTo(&w,QPoint(0,44)).y()<=w.height());
    const auto* selected=widget("bus1");
    CHECK(selected->visibleRegion().boundingRect().width()==selected->width());
    CHECK(widget("mixerJack1")->isVisible());
    CHECK(std::abs(widget("gain16")->height()-widget("gain1")->height())<2);
    CHECK(w.grab().save(dir+"/Touch.png"));
    CHECK(click("bus17"));
    tap(list,list->bounds(1,InsertList::Name).center());pump();
    utility=effectDialog(w,FirstBus,1);CHECK(utility && utility->isWindow());
    CHECK(utility->grab().save(dir+"/Touch-Effect.png"));utility->close();pump();
    CHECK(w.song==*saved);w.stop();
    // Sixteen tracks and all four pinned groups occupy separate, genuinely
    // scrollable banks. Selecting the last destination must not operate on
    // a clipped or recycled strip. Master and both sockets remain reachable.
    w.edit([&]{
        for(int i=3;i<Master;i++){
            w.song.activate(i);
            w.song.tracks[i].name="Part "+std::to_string(i+1);
        }
        for(int i=1;i<devices::MaxBuses;i++)
            r.groups[i]={"Group "+std::to_string(i+1),100,false,true};
    });
    pump();pump();
    CHECK(w.song.valid() && w.song.trackCount()==Master && !widget("addMixerBus")->isEnabled());
    auto* tracks=w.mixer->findChild<QScrollArea*>("mixerBank");
    auto* pins=w.mixer->findChild<QScrollArea*>("mixerDock");
    CHECK(tracks && pins && tracks->isVisible() && pins->isVisible());
    for(auto* area:{tracks,pins}){
        auto* bar=area->horizontalScrollBar();
        CHECK(bar->isVisible() && bar->maximum()>0);
        bar->setValue(bar->maximum());pump();
    }
    CHECK(click("bus15") && w.mixer->selectedBus()==15);
    CHECK(widget("mixerJack15")->isVisible() && widget("mixerJack20")->isVisible());
    CHECK(!widget("mixerJack0")->isVisible() && !widget("mixerJack17")->isVisible());
    auto* locked=widget("mixerJack16");
    CHECK(locked->isVisible() && !locked->visibleRegion().isEmpty());
    CHECK(action(popup("mixerJack20"),"mixerOnly20"));
    CHECK(r.outputs[15]==devices::Routing::bit(20) && r.outputs[0]==devices::Routing::bit(17));
    CHECK(!widget("mixerJack17")->isVisible() && widget("mixerJack20")->isVisible());
    CHECK(w.grab().save(dir+"/Full-bank.png"));
    auto* routing=widget("mixerRoute");
    CHECK(routing->accessibleName().contains("Group 4"));
    CHECK(click("mixerRoute"));
    CHECK(action(qobject_cast<QMenu*>(QApplication::activePopupWidget()),"mixerOnly17"));
    CHECK(r.outputs[15]==devices::Routing::bit(17));
    const auto full=std::make_unique<Song>(w.song);
    const auto many=tmp.filePath("Full-bank.ayaori");
    CHECK(w.saveAs(many));w.newProject();pump();w.openFile(many);pump();
    CHECK(w.song==*full);
    std::puts("Mixer: empty, source pads, Tab navigation, routing, pinning, effect window, feedback prevention, deletion/undo, saved live/export and touch verified");
    return 0;
}
} // namespace ui
