// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <cstdio>

namespace ui {
static void sendMouse(QWidget* widget,QPoint p,QEvent::Type type,Qt::MouseButton b=Qt::LeftButton){
    QMouseEvent event(type,p,widget->mapToGlobal(p),b,type==QEvent::MouseButtonRelease?Qt::NoButton:b,Qt::NoModifier);
    QApplication::sendEvent(widget,&event);
}
static void tap(QWidget* widget,QPoint p,Qt::MouseButton b=Qt::LeftButton) {
    sendMouse(widget,p,QEvent::MouseButtonPress,b);sendMouse(widget,p,QEvent::MouseButtonRelease,b);
    QApplication::processEvents();
}
static void key(QWidget& w,int k,Qt::KeyboardModifiers m=Qt::NoModifier) {
    QKeyEvent press(QEvent::KeyPress,k,m),release(QEvent::KeyRelease,k,m);
    QApplication::sendEvent(&w,&press);QApplication::sendEvent(&w,&release);QApplication::processEvents();
}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"desktop workflow:%d: %s\n",__LINE__,#x);return 1;}}while(false)
int smoke(const QString& dir) {
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    Window w(true);
    w.resize(1440,900);w.show();w.activateWindow();QApplication::processEvents();
    auto capture=[&](QString view){QApplication::processEvents();return w.grab().save(dir+"/"+view+".png");};
    CHECK(w.mode==View::Arrange && w.arrange->isVisible() && !w.mixer->isVisible());
    tap(w.arrange,w.arrange->cell(1,1).center());
    CHECK(w.track==1&&w.slot==1);
    sendMouse(w.arrange,w.arrange->cell(2,0).center(),QEvent::MouseButtonDblClick);
    QApplication::processEvents();
    CHECK(w.mode==View::Piano && w.track==2 && !w.arrange->isVisible());
    key(w,Qt::Key_F7);CHECK(w.mode==View::Arrange && w.arrange->isVisible());
    auto before=w.song;
    auto where=w.roll->noteRect({0,5*Step,Step,55,96}).center();
    tap(w.roll,where);
    CHECK(w.clip().notes.size()==before.tracks[2].clips[0].notes.size()+1);
    CHECK(w.clip().notes.back().pitch==55 && w.clip().notes.back().tick==5*Step);
    auto changed=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==before);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==changed);
    CHECK(w.saveAs(dir+"/night.ayaori"));
    w.load(Song{});w.openFile(dir+"/night.ayaori");CHECK(w.song==changed);
    tap(w.play,w.play->rect().center());CHECK(w.sound.playing());
    std::array<float,1024> audio{};
    w.sound.pull(audio.data(),512);CHECK(w.sound.position()==512&&w.sound.getPeak()>0);
    key(w,Qt::Key_Space);CHECK(!w.sound.playing());
    w.seek(7*PPQ+Step);tap(w.roll,w.roll->noteRect(w.clip().notes[5]).center());
    CHECK(capture("arrangement"));
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano && capture("piano"));
    key(w,Qt::Key_F8);CHECK(w.mode==View::Automation&&w.lanes->isVisible());
    key(w,Qt::Key_F9);CHECK(w.mode==View::Mixer&&w.mixer->isVisible()&& !w.roll->isVisible());
    key(w,Qt::Key_Escape);CHECK(w.mode==View::Arrange);
    for(auto button:w.findChildren<QToolButton*>())if(dynamic_cast<Button*>(button))CHECK(!button->accessibleName().isEmpty());
    std::puts("Qt workflow: clip activation / note edit / undo-redo / save-reopen / transport / F7-F9 OK");
    return 0;
}
}
