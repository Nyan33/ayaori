// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "src/devices/ui/insert_list.hpp"
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QSlider>
#include <QScrollArea>
#include <QTemporaryDir>
#include <cstring>

namespace ui {
using devices::DeviceRack;
using devices::Delay;
using devices::ui::InsertList;

static void pump() {
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
    QApplication::processEvents();
}

int fxSmoke(const QString& dir){
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    // A native Windows work area can be smaller than the full desktop layout.
    // Keep the real Studio widget at its requested pixel size inside a
    // scrollable host if the window manager clamps the initial window.
    // QWidget::grab captures this widget directly, never a scaled bitmap.
    QScrollArea viewport;
    Window w(true,tmp.filePath("preferences.json"),tmp.path());
    w.load(demo());
    const QSize desktop(1440,900);
    w.resize(desktop);w.show();w.activateWindow();pump();
    std::printf("Native client: %d x %d\\n",w.width(),w.height());
    if(w.size()!=desktop || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);
        viewport.setWidgetResizable(false);
        viewport.setWidget(&w);
        w.resize(desktop);w.show();viewport.show();viewport.activateWindow();pump();
    }
    CHECK(w.size()==desktop);
    const auto empty=w.song;
    CHECK(w.mode==View::Arrange && empty.rack==devices::State{});
    key(w,Qt::Key_F9);
    auto* rack=dynamic_cast<DeviceRack*>(w.mixer->findChild<QWidget*>("deviceRack"));
    CHECK(w.mode==View::Mixer && rack && rack->isVisible());
    auto click=[&](QString name,Qt::MouseButton button=Qt::LeftButton) {
        auto* target=w.findChild<QWidget*>(name);
        if(!target || !target->isVisible() || !target->isEnabled())return false;
        tap(target,target->rect().center(),button);pump();return true;
    };
    CHECK(click("bus1") && rack->selectedBus()==1);
    auto& fx=w.song.rack.bus[1];
    for(int i=1;i<=10;++i){
        CHECK(click("addFx"));
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        CHECK(menu && menu->objectName()=="mixerTools");
        for(const auto& item:devices::FxCatalog){
            const auto key="add_"+QString::fromUtf8(item.key.data(),qsizetype(item.key.size()));
            CHECK(bool(menu->findChild<QAction*>(key))==(item.type!=devices::Fx::Neptunia));
        }
        if(i==1)CHECK(menu->grab().save(dir+"/catalog.png"));
        CHECK(workflow::selectMixerTool("delay"));
        w.window()->activateWindow();w.setFocus();pump();
        CHECK(fx.count==i && rack->selectedInsert()==i && rack->selectedPage()==devices::Page::Delay);
    }
    std::puts("Studio: F9, Bass, ten Mixer tools -> Delay selections");
    auto* list=dynamic_cast<InsertList*>(rack->findChild<QWidget*>("insertList"));
    CHECK(list && list->isVisible());
    auto point=[&](int id,InsertList::Part part){return list->bounds(id,part).center();};
    CHECK(!rack->findChild<QWidget*>("delayTime") && w.effectEditors.isEmpty());
    tap(list,point(10,InsertList::Name));pump();
    auto* tenth=workflow::effectDialog(w,1,10);
    CHECK(tenth && !tenth->isModal() && click("delaySync"));
    bool foundType=false;
    QTimer::singleShot(0,&w,[&]{
        if(auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget())){
            auto* type=menu->actions().last();
            if(type->text()=="Type value…"){foundType=true;type->trigger();}
            menu->close();
        }
    });
    CHECK(click("delayTime",Qt::RightButton) && foundType);
    auto* editor=tenth->findChild<QDoubleSpinBox*>("typeValue");
    CHECK(editor && editor->isVisible());
    editor->setValue(164);key(*editor,Qt::Key_Return);pump();
    CHECK(fx.get<Delay>(10).ms==164 && !fx.get<Delay>(10).sync);
    CHECK(!list->bounds(7,InsertList::Power).isEmpty());
    tap(list,point(9,InsertList::Name));pump();
    auto* ninth=workflow::effectDialog(w,1,9);
    CHECK(ninth && tenth!=ninth && tenth->isVisible());
    auto* feedback=ninth->findChild<QWidget*>("feedback");
    CHECK(feedback && feedback->isVisible());
    drag(feedback,feedback->rect().center(),feedback->rect().center()-QPoint(0,35));
    CHECK(fx.get<Delay>(9).feedback>28 && fx.get<Delay>(10).feedback==28);
    tap(list,point(7,InsertList::Power));CHECK(!fx.find(7)->enabled());
    const auto beforeMix=w.song;
    auto knob=point(8,InsertList::Mix);
    drag(list,knob,knob+QPoint(0,70));CHECK(fx.find(8)->mix==30);
    const auto mixed=w.song;
    w.window()->activateWindow();list->setFocus();pump();
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==beforeMix);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==mixed);
    drag(list,point(10,InsertList::Grip),point(8,InsertList::Grip));pump();
    CHECK(fx.index(10)==7 && fx.index(8)==8 && fx.index(9)==9);
    CHECK(fx.find(8)->mix==30 && !fx.find(7)->enabled());
    for(int i=1;i<=6;++i)CHECK(fx.get<Delay>(i)==Delay{true} && fx.index(i)==i-1 && fx.find(i)->mix==100);
    for(int i:{0,2,devices::Master})CHECK(w.song.rack.bus[i]==empty.rack.bus[i]);
    const auto ordered=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==mixed);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==ordered);
    // Slot shortcuts must not invoke global clip duplication, rewind or
    // leave the mixer. Cancel must stop the current drag, not just redraw it.
    list->setFocus();
    key(*list,Qt::Key_D,Qt::ControlModifier);
    CHECK(fx.count==11 && fx.get<Delay>(11).ms==164 && w.song.tracks==ordered.tracks);
    key(*list,Qt::Key_Delete);
    CHECK(fx.count==10 && !fx.find(11));
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(fx.count==11);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==ordered);
    CHECK(rack->selectInsert(10));pump();
    auto cancel=[&](QWidget* target,QPoint pos){
        target->setFocus();
        sendMouse(target,pos,QEvent::MouseButtonPress);
        sendMouse(target,pos+QPoint(0,20),QEvent::MouseMove);
        // The detached knob auditions its own draft and the chain Mix
        // control edits in place. Escape must leave neither change behind.
        if(target==list ? w.song==ordered : w.song!=ordered)return false;
        key(*target,Qt::Key_Escape);
        sendMouse(target,pos+QPoint(0,30),QEvent::MouseMove);
        sendMouse(target,pos+QPoint(0,30),QEvent::MouseButtonRelease);
        return w.song==ordered && w.mode==View::Mixer;
    };
    CHECK(!list->bounds(10,InsertList::Mix).isEmpty());
    CHECK(cancel(list,point(10,InsertList::Mix)));
    CHECK(workflow::effectDialog(w,1,10)==tenth);
    auto* delayKnob=tenth->findChild<QWidget*>("delayTime");
    tenth->activateWindow();pump();
    CHECK(delayKnob && cancel(delayKnob,delayKnob->rect().center()) && tenth->isVisible());
    w.window()->activateWindow();pump();
    auto project=QDir(dir).absoluteFilePath("Ten-Delays.ayaori");
    CHECK(w.saveAs(project));
    int schema=0;CHECK(readSong(pathOf(project),&schema)==ordered && schema==6);
    auto* balance=w.findChild<QSlider*>("balance1");
    CHECK(balance && balance->isVisible());
    auto c=balance->rect().center();drag(balance,c,c-QPoint(0,16));
    const auto wanted=w.song;
    CHECK(wanted.tracks[1].balance!=50);
    auto combined=QDir(dir).absoluteFilePath("Studio-FX.ayaori");
    CHECK(w.saveAs(combined));
    CHECK(readSong(pathOf(combined),&schema)==wanted && schema==5);
    w.load(Song{});w.openFile(project);CHECK(w.song==ordered && !w.history.canUndo());
    w.openFile(combined);CHECK(w.song==wanted && !w.history.canUndo());
    CHECK(w.effectEditors.isEmpty());
    w.window()->activateWindow();w.setFocus();pump();
    key(w,Qt::Key_F9);pump();
    CHECK(click("bus1") && click("fxView"));
    CHECK(!list->bounds(1,InsertList::Name).isEmpty() && !list->bounds(10,InsertList::Name).isEmpty());
    tap(list,point(10,InsertList::Name));pump();
    tenth=workflow::effectDialog(w,1,10);
    CHECK(rack->selectedInsert()==10 && tenth);
    auto* time=tenth->findChild<QWidget*>("delayTime");
    w.window()->activateWindow();w.setFocus();pump();
    std::printf("Window %d x %d, rack %d x %d, list height %d, inspector visible %d\n",
                w.width(),w.height(),rack->width(),rack->height(),list->height(),time && time->isVisible());
    CHECK(w.size()==QSize(1440,900) && time && time->isVisible());
    // Ten distinct populated slots plus the next empty slot, not the
    // old inspector's fixed row pitch. Check all hit targets fit.
    const auto tenPlusVacancy=[&]{
        auto* next=list->findChild<QWidget*>("nextInsert");
        if(!next || !next->isVisible() || !next->isEnabled() ||
           next->property("fxRow").toInt()!=10 || !list->rect().contains(next->geometry()))return false;
        const int pitch=next->height();
        if(pitch<32 || next->y()!=10*pitch || list->height()!=11*pitch)return false;
        std::array<bool,10> seen{};
        for(int id=1;id<=10;++id){
            const auto row=list->bounds(id,InsertList::Name);
            if(!list->rect().contains(row) || row.height()!=pitch || row.y()%pitch!=0 ||
               row.y()/pitch>=10 || seen[row.y()/pitch])return false;
            seen[row.y()/pitch]=true;
            for(auto part:{InsertList::Grip,InsertList::Power,InsertList::Mix,InsertList::Menu}){
                const auto hit=list->bounds(id,part);
                if(!list->rect().contains(hit) || hit.y()!=row.y() || hit.intersects(row))return false;
            }
        }
        return true;
    };
    CHECK(tenPlusVacancy());
    if(w.sound.looping())w.loop->click();
    CHECK(!w.sound.looping() && click("play") && w.sound.playing());
    const auto plan=compile(w.song);
    const auto total=plan.frames*4;
    QByteArray received;
    bool captured=false;
    for(int i=0;received.size()<total;++i){
        auto part=w.sound.read(std::min<qsizetype>(4097,total-received.size()));
        CHECK(!part.isEmpty());
        received.append(part);
        if(i%8==0)w.refresh();
        if(!captured && w.sound.position()>=3*Rate){
            w.refresh();
            CHECK(w.mixer->peak(1,0)>0 && w.mixer->peak(devices::Master,1)>0);
            CHECK(w.grab().save(dir+"/Studio-10-Delay.png"));
            captured=true;
        }
    }
    CHECK(captured && !w.sound.playing() && w.sound.position()==plan.frames);
    w.stop();
    auto path=tmp.filePath("output.wav");
    bool requested=false;
    QTimer::singleShot(0,&w,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        dialog->findChild<QComboBox*>("format")->setCurrentIndex(0);
        dialog->findChild<QLineEdit*>("destination")->setText(path);
        requested=true;dialog->findChild<QPushButton*>("render")->click();
    });
    key(w,Qt::Key_R,Qt::ControlModifier|Qt::ShiftModifier);
    QFile file(path);CHECK(requested && file.open(QIODevice::ReadOnly));
    const auto wave=file.readAll();
    CHECK(wave.size()==44+total && wave.mid(44)==received);
    QFile out(dir+"/Studio-FX.wav");CHECK(out.open(QIODevice::WriteOnly) && out.write(wave)==wave.size());
    auto dry=wanted;dry.rack={};
    const auto dryPlan=compile(dry);
    int diff=0,peak=0;
    for(int pos=0;pos<plan.frames;pos+=512){
        std::array<float,1024> scratch{};
        const int n=std::min(plan.frames-pos,512);
        render(dryPlan,pos,n,scratch.data());
        for(int i=0;i<2*n;++i){
            int16_t pcm;
            std::memcpy(&pcm,received.constData()+pos*4+i*2,2);
            if(pcm!=quantize(scratch[i]))++diff;
            peak=std::max(peak,std::abs(int(pcm)));
        }
    }
    std::printf("Play and File Export: %d PCM samples identical; %d differ from dry. Peak %d/32767\n",plan.frames*2,diff,peak);
    CHECK(diff>plan.frames && peak<32767);
    w.resize(1100,720);pump();CHECK(w.size()==QSize(1100,720));
    CHECK(rack->width()<480 && rack->isVisible() && tenPlusVacancy());
    CHECK(w.grab().save(dir+"/Studio-compact.png"));
    CHECK(click("showAnalysis") && click("showRack") && w.song==wanted);
    CHECK(click("fxView") && time->isVisible());
    CHECK(tenth->grab().save(dir+"/Studio-inspector.png"));
    w.resize(800,680);pump();
    CHECK(click("backToChannels") && !rack->isVisible() && click("bus1") && rack->isVisible());
    CHECK(w.song==wanted);
    std::puts("Two inspector edits, #7 bypass, #8 30%, #10 before #8, undo/redo, v6/v5 reopen, narrow panel OK");
    return 0;
}
} // namespace ui
