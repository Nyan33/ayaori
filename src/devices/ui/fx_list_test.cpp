// SPDX-License-Identifier: GPL-3.0-only
#include "device_rack.hpp"
#include "insert_list.hpp"
#include "../studies.hpp"
#include "../tests/check.hpp"
#include "../../../project.hpp"
#include <QApplication>
#include <QDoubleSpinBox>
#include <QDir>
#include <QMenu>
#include <QProcess>
#include <QSpinBox>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;
using ui::InsertList;

static void pump() {
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
    QApplication::processEvents();
}
static QWidget* control(QWidget& parent,QString name) {
    auto* w=parent.findChild<QWidget*>(name);
    CHECK(w && w->isVisible() && w->isEnabled());
    return w;
}
static void click(QWidget* w,QPoint at={},Qt::MouseButton button=Qt::LeftButton) {
    // Give the offscreen window a real enter/move before opening a native
    // popup; otherwise Qt can deliver the first click to the parent instead.
    QTest::mouseMove(w,at.isNull()?w->rect().center():at);
    QApplication::processEvents();
    QTest::mouseClick(w,button,Qt::NoModifier,at);
    pump();
}
static void drag(QWidget* w,QPoint from,QPoint to) {
    QTest::mousePress(w,Qt::LeftButton,Qt::NoModifier,from);
    for (int i=1;i<=12;++i) QTest::mouseMove(w,from+(to-from)*i/12);
    QTest::mouseRelease(w,Qt::LeftButton,Qt::NoModifier,to);
    pump();
}
static void action(QString name) {
    auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
    CHECK(menu && menu->isVisible());
    int actions=0;
    QAction* selected{};
    for (auto* a:menu->actions()) {
        if (a->isEnabled() && !a->isSeparator()) ++actions;
        if (a->objectName()==name) selected=a;
    }
    if (menu->objectName()=="fxCatalog") CHECK(actions==int(FxCatalog.size()));
    CHECK(selected && selected->isEnabled());
    const auto pt=menu->actionGeometry(selected).center();
    CHECK(menu->actionAt(pt)==selected);
    QSignalSpy triggered(selected,&QAction::triggered);
    if (name=="add_limiter") {
        for(int i=0;i<20 && menu->activeAction()!=selected;++i) QTest::keyClick(menu,Qt::Key_Down);
        CHECK(menu->activeAction()==selected);
        QTest::keyClick(menu,Qt::Key_Return);
    } else {
        QTest::mouseMove(menu,pt+QPoint(-35,-12));
        QTest::mouseMove(menu,pt);
        CHECK(menu->activeAction()==selected);
        QTest::mouseClick(menu,Qt::LeftButton,Qt::NoModifier,pt);
    }
    CHECK(triggered.size()==1);
    pump();
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const auto args=QCoreApplication::arguments();
    QDir out(argc>1 && args.at(1)!="--temp" ? args.at(1) : tmp.path());
    auto capture=[&](QWidget* w,QString file){
        CHECK(w->grab().save(out.filePath("Ayaori-"+file+".png")));
    };
    DeviceRack rack;
    History h;
    h.song=studies();
    int edits=0;
    rack.setSession(&h,[&]{++edits;});
    rack.selectBus(1);
    rack.resize(620,880);
    rack.show(); pump();
    auto* list=static_cast<InsertList*>(rack.findChild<QWidget*>("insertList"));
    CHECK(list);
    auto& fx=h.song.rack.bus[1];
    const auto empty=h.song;
    CHECK(fx.count==0);
    for (int i=0;i<10;++i) {
        click(control(rack,"addFx"));
        if (!i) {
            CHECK(QApplication::activePopupWidget());
            capture(QApplication::activePopupWidget(),"Catalog");
        }
        action("add_delay");
        CHECK(fx.count==i+1 && edits==i+1);
        CHECK(rack.selectedPage()==Page::Delay && rack.selectedInsert()==i+1);
    }
    std::cout << "Ten Add FX clicks with pointer menu selection, ten independent delay IDs" << std::endl;
    auto point=[&](int id,InsertList::Part part) {
        const auto rect=list->bounds(id,part);
        CHECK(!rect.isEmpty());
        return rect.center();
    };
    click(control(rack,"delaySync"));
    click(control(rack,"delayTime"),{},Qt::RightButton);
    auto* editor=rack.findChild<QDoubleSpinBox*>("typeValue");
    CHECK(editor);
    editor->setValue(164);
    QTest::keyClick(editor,Qt::Key_Return); pump();
    CHECK(fx.get<Delay>(10).ms==164 && !fx.get<Delay>(10).sync);
    click(list,point(9,InsertList::Name));
    auto* feedback=control(rack,"feedback");
    const auto center=feedback->rect().center();
    drag(feedback,center,center-QPoint(0,35));
    CHECK(fx.get<Delay>(9).feedback>28 && fx.get<Delay>(10).feedback==28);
    click(list,point(7,InsertList::Power));
    CHECK(!fx.find(7)->enabled() && fx.find(8)->enabled());
    const auto beforeMix=h.song;
    const auto mix=point(8,InsertList::Mix);
    const int count=edits;
    drag(list,mix,mix+QPoint(0,70));
    CHECK(edits==count+1 && fx.find(8)->mix==30);
    const auto mixed=h.song;
    CHECK(h.undo() && h.song==beforeMix);
    rack.refresh(); pump();
    CHECK(h.redo() && h.song==mixed);
    rack.refresh(); pump();
    drag(list,point(10,InsertList::Grip),point(8,InsertList::Grip));
    CHECK(fx.index(10)==7 && fx.index(8)==8 && fx.index(9)==9);
    CHECK(rack.selectedInsert()==10 && fx.get<Delay>(10).ms==164);
    const auto wanted=h.song;
    CHECK(h.undo() && h.song==mixed);
    rack.refresh(); pump();
    CHECK(h.redo() && h.song==wanted);
    rack.refresh(); pump();
    for (int id=1;id<=6;++id) {
        CHECK(fx.index(id)==id-1);
        CHECK(fx.get<Delay>(id)==Delay{true} && fx.find(id)->mix==100);
    }
    CHECK(fx.find(8)->mix==30 && !fx.find(7)->enabled() && fx.get<Delay>(9).feedback>28);
    for (int i:{0,2,Master}) CHECK(h.song.rack.bus[i]==empty.rack.bus[i]);
    auto file=std::filesystem::path(out.filePath("Ayaori-Ten.ayaori").toStdString());
    saveSong(h.song,file);
    rack.setSession(nullptr,{});
    h=History{};
    int version=0;
    h.song=readSong(file,&version);
    CHECK(version==6 && h.song==wanted && !h.canUndo());
    rack.setSession(&h,[&]{++edits;}); pump();
    click(control(rack,"fxView"));
    click(list,point(10,InsertList::Name));
    Stream playback(h.song);
    std::array<float,1024> audio{};
    playback.render(0,512,audio.data());
    rack.setMeters(playback.player.meters());
    capture(&rack,"Ten");
    click(control(rack,"fxView"));
    CHECK(point(1,InsertList::Name).y()<point(10,InsertList::Name).y());
    CHECK(control(rack,"delayTime")->isVisible());
    rack.setMeters(playback.player.meters());
    capture(&rack,"Full");
    std::cout << "10x Delay, two inspector edits, #7 bypass, #8 30% via knob, #10 reordered, "
                 "undo/redo, save + reopen verified" << std::endl;
    if (argc>2) {
        QProcess host;
        host.setProcessChannelMode(QProcess::ForwardedChannels);
        host.start(QCoreApplication::arguments().at(2),
                   {"--inserts-smoke",out.filePath("host"),out.filePath("Ayaori-Ten.ayaori")});
        CHECK(host.waitForStarted() && host.waitForFinished(60000));
        CHECK(host.exitStatus()==QProcess::NormalExit && host.exitCode()==0);
    }
    click(list,point(8,InsertList::Menu)); action("fxDuplicate");
    CHECK(fx.count==11 && fx.entries[9].id==11 && fx.find(11)->mix==30);
    click(list,point(11,InsertList::Mix),Qt::RightButton);
    auto* exact=rack.findChild<QSpinBox*>("typeMix");
    CHECK(exact); exact->setValue(66);
    QTest::keyClick(exact,Qt::Key_Return); pump();
    CHECK(fx.find(11)->mix==66 && fx.find(8)->mix==30);
    click(list,point(11,InsertList::Menu)); action("fxReplace"); action("add_eq");
    CHECK(fx.count==11 && !fx.find(11) && fx.find(12)->type()==Fx::Eq);
    click(list,point(12,InsertList::Menu)); action("fxInsert"); action("add_room");
    CHECK(fx.count==12 && fx.index(13)+1==fx.index(12));
    click(list,point(13,InsertList::Menu)); action("fxDown");
    CHECK(fx.index(12)+1==fx.index(13));
    click(list,point(13,InsertList::Menu)); action("fxRemove");
    CHECK(fx.count==11 && !fx.find(13) && fx.find(12));
    CHECK(h.undo() && fx.count==12);
    rack.refresh(); pump();
    for (int i=12;i<16;++i) {click(control(rack,"addFx")); action("add_comp");}
    CHECK(fx.count==16 && !rack.findChild<QWidget*>("addFx")->isEnabled());
    rack.selectBus(Master); pump();
    click(control(rack,"nextInsert")); action("add_limiter");
    CHECK(h.song.rack.bus[Master].count==4 && fx.count==16);
    // A blank project must expose the same real catalog on Master, with
    // no stale inspector after deleting or undoing its last instance.
    rack.setSession(nullptr,{});
    h=History{};
    rack.setSession(&h,[&]{++edits;});
    rack.resize(480,480); pump();
    CHECK(rack.selectedPage()==Page::Empty);
    CHECK(control(rack,"nextInsert")->accessibleName().endsWith("01"));
    click(control(rack,"nextInsert")); action("add_comp");
    CHECK(control(rack,"nextInsert")->accessibleName().endsWith("02"));
    CHECK(rack.selectedPage()==Page::Dynamics && rack.selectedInsert()==1);
    auto& main=h.song.rack.bus[Master];
    click(list,point(1,InsertList::Name));
    QTest::keyClick(list,Qt::Key_D,Qt::ControlModifier); pump();
    CHECK(main.count==2 && rack.selectedInsert()==2);
    QTest::keyClick(list,Qt::Key_Up,Qt::ShiftModifier); pump();
    CHECK(main.index(2)==0);
    QTest::keyClick(list,Qt::Key_B); pump();
    CHECK(!main.find(2)->enabled() && main.find(1)->enabled());
    QTest::keyClick(list,Qt::Key_Left); pump();
    CHECK(main.find(2)->mix==99);
    QTest::mouseClick(list,Qt::LeftButton,Qt::AltModifier,point(2,InsertList::Mix)); pump();
    CHECK(main.find(2)->mix==100);
    QTest::keyClick(list,Qt::Key_Delete); pump();
    QTest::keyClick(list,Qt::Key_Delete); pump();
    CHECK(main.count==0 && rack.selectedPage()==Page::Empty);
    CHECK(h.undo()); rack.refresh(); pump();
    CHECK(main.count==1 && rack.selectedInsert()==1);
    CHECK(h.redo()); rack.refresh(); pump();
    CHECK(main.count==0 && rack.selectedPage()==Page::Empty);
    rack.selectBus(0); pump();
    for (auto& info:FxCatalog) {
        click(control(rack,"addFx"));
        action("add_"+QString::fromUtf8(info.key.data(),qsizetype(info.key.size())));
        CHECK(rack.selectedPage()==Page(int(info.type)));
    }
    CHECK(h.song.rack.bus[0].count==int(FxCatalog.size()) && main.count==0);
    std::cout << "Empty Master, keyboard, implicit focus, undo last slot, 480px all catalog editors verified" << std::endl;
    std::cout << "UI: duplicate, numeric Mix, replace, insert before, move down, delete, undo, "
                 "capacity and independent Master add verified" << std::endl;
}
