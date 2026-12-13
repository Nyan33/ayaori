// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "src/devices/tests/check.hpp"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QThread>
#include <QTouchEvent>
#include <cmath>
#include <iostream>
#include <numbers>

namespace ui {
namespace {
template<class Fn> void settle(Fn done,int limit=6500) {
    QElapsedTimer clock;
    clock.start();
    do {
        QApplication::processEvents();
        if(done())return;
        QThread::msleep(2);
    } while(clock.elapsed()<limit);
    throw std::runtime_error("Live input smoke timed out");
}
double tone(const std::vector<float>& samples,int midi) {
    double r=0,i=0;
    const double step=2*std::numbers::pi*440.*std::exp2((midi-69)/12.)/Rate;
    for(size_t j=0;j<samples.size();++j){
        r+=samples[j]*std::cos(j*step);
        i+=samples[j]*std::sin(j*step);
    }
    return 2*std::hypot(r,i)/samples.size();
}
}

void liveSmoke(Window& w,const QString& directory) {
    QDir out(directory);
    auto unchanged=w.song;
    const auto originalPlan=w.compileLive(w.song);
    w.resize(1240,740);
    w.show();
    w.activateWindow();
    w.changeView(View::Piano);
    auto* roll=w.roll;
    auto& live=w.sound.liveKeys;
    using State=LiveMonitor::State;
    auto press=[&](int code,bool down=true,bool repeated=false,Qt::KeyboardModifiers mods={}){
        QKeyEvent event(down?QEvent::KeyPress:QEvent::KeyRelease,code,mods,{},repeated);
        QApplication::sendEvent(roll,&event);
    };
    auto pointer=[&](int pitch,QEvent::Type kind){
        auto point=QPoint(15,roll->noteRect({0,0,Step,pitch,0}).center().y());
        QMouseEvent event(kind,point,roll->mapToGlobal(point),kind==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                          kind==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(roll,&event);
    };
    using Block=std::array<float,512>;
    auto pull=[&]{
        if(live.state()==State::Failed)throw std::runtime_error(live.error().toStdString());
        Block block;
        w.sound.pull(block.data(),256);
        return block;
    };
    auto voiced=[](const Block& block){
        return std::any_of(block.begin(),block.end(),[](float v){return std::abs(v)>1.e-5f;});
    };
    auto capture=[&]{
        std::vector<float> samples;
        settle([&]{
            auto b=pull();
            if(voiced(b))for(size_t i=0;i<b.size();i+=2)samples.push_back(b[i]);
            return samples.size()>=8192;
        });
        samples.erase(samples.begin(),samples.begin()+3072);
        return samples;
    };
    auto quiet=[&]{
        int zeros=0;
        settle([&]{
            zeros=voiced(pull())?0:zeros+1;
            return zeros>=36;
        });
        CHECK(!voiced(pull()));
    };
    auto start=[&]{
        CHECK(!roll->armed() && w.keyButton->isVisible() && w.keyButton->isEnabled());
        w.keyButton->click();
        settle([&]{return live.state()==State::Ready || live.state()==State::Failed;});
        CHECK(roll->armed() && w.keyAction->isChecked() && w.keyButton->isChecked());
        CHECK(live.state()==State::Ready);
        w.syncKeys();
        CHECK(roll->hasFocus());
    };
    QApplication::processEvents();
    start();
    CHECK(!w.sound.playing() && !voiced(pull()));
    press(Qt::Key_A);
    press(Qt::Key_A,false,true);
    press(Qt::Key_A,true,true);
    CHECK(roll->keys.owners[60]==Roll::Typing);
    auto c=capture();
    CHECK(tone(c,60)>.025 && tone(c,67)<.01);
    press(Qt::Key_G);
    auto chord=capture();
    CHECK(tone(chord,60)>.025 && tone(chord,67)>.025);
    CHECK(w.grab().save(out.filePath("vst-live-desktop.png")));
    press(Qt::Key_A,false,false,Qt::ShiftModifier);
    auto g=capture();
    CHECK(tone(g,67)>.025);
    press(Qt::Key_G,false);
    quiet();
    CHECK(live.state()==State::Ready && !w.sound.position() && !w.sound.playing());
    std::cout<<"Typing keyboard C4="<<tone(c,60)<<" + G4="<<tone(chord,67)
             <<", held G4="<<tone(g,67)<<", release passed\n";

    press(Qt::Key_Z);press(Qt::Key_Z,false);
    press(0x0424); // Ф is the physical A key
    CHECK(roll->keys.owners[48]==Roll::Typing && tone(capture(),48)>.025);
    press(0x0424,false);
    press(Qt::Key_X);press(Qt::Key_X,false);
    quiet();
    auto tool=roll->tool;
    press(Qt::Key_E);CHECK(roll->tool==tool && roll->keys.owners[63]);
    QFocusEvent lost(QEvent::FocusOut);
    QApplication::sendEvent(roll,&lost);
    CHECK(!roll->keys.owners[63]);quiet();

    pointer(60,QEvent::MouseButtonPress);
    CHECK(roll->keys.owners[60]==Roll::PointerKey && tone(capture(),60)>.025);
    press(Qt::Key_A);
    pointer(67,QEvent::MouseMove);
    CHECK(roll->keys.owners[60]==Roll::Typing && roll->keys.owners[67]==Roll::PointerKey);
    CHECK(tone(capture(),67)>.025);
    pointer(67,QEvent::MouseButtonRelease);
    CHECK(roll->keys.owners[60]==Roll::Typing && !roll->keys.owners[67]);
    press(Qt::Key_A,false);quiet();

    // Hear a dry E4 over the existing cached C4/G4 clip without altering it.
    press(Qt::Key_D);capture();
    CHECK(w.sound.start());
    std::vector<float> overlay;
    devices::Player reference(originalPlan);
    for(int i=0;i<32;++i) {
        QThread::msleep(5);
        Block dry;
        reference.render(originalPlan,256*i,256,dry.data(),false);
        auto b=pull();
        for(int k=0;k<512;k+=2)overlay.push_back(b[k]-dry[k]);
    }
    CHECK(tone(overlay,64)>.025 && tone(overlay,60)<.01 && tone(overlay,67)<.01);
    CHECK(w.sound.position()==8192);
    w.sound.pause();
    press(Qt::Key_D,false);quiet();
    std::cout<<"Live E4 over cached C4/G4, isolated gain="<<tone(overlay,64)<<"\n";

    w.prefs.touch=true;
    w.resize(960,620);
    w.applyDensity();
    QApplication::processEvents();
    roll->showKeyRange();
    QPointingDevice pad("Live keys fixture",905,QInputDevice::DeviceType::TouchScreen,
                        QPointingDevice::PointerType::Finger,QInputDevice::Capability::Position,5,0);
    auto touch=[&](QEvent::Type kind,int pitch,QEventPoint::State state){
        auto p=QPoint(15,roll->noteRect({0,0,Step,pitch,0}).center().y());
        QList<QEventPoint> points;
        if(kind!=QEvent::TouchCancel)points<<QEventPoint(1,state,roll->mapTo(&w,p),roll->mapToGlobal(p));
        QTouchEvent ev(kind,&pad,Qt::NoModifier,points);
        QApplication::sendEvent(roll,&ev);
        CHECK(ev.isAccepted());
    };
    touch(QEvent::TouchBegin,64,QEventPoint::State::Pressed);
    CHECK(tone(capture(),64)>.025);
    CHECK(w.grab().save(out.filePath("vst-live-touch.png")));
    touch(QEvent::TouchUpdate,67,QEventPoint::State::Updated);
    CHECK(roll->keys.owners[67]==Roll::PointerKey && !roll->keys.owners[64]);
    CHECK(tone(capture(),67)>.025);
    touch(QEvent::TouchEnd,67,QEventPoint::State::Released);
    quiet();
    touch(QEvent::TouchBegin,60,QEventPoint::State::Pressed);
    CHECK(tone(capture(),60)>.025);
    touch(QEvent::TouchCancel,60,QEventPoint::State::Released);
    CHECK(!roll->keys.pointer && !roll->keys.owners[60]);
    quiet();
    std::cout<<"Qt finger begin, slide, lift and cancellation passed\n";
    w.prefs.touch=false;
    w.applyDensity();
    w.stop();
    CHECK(!roll->armed() && !voiced(pull()));
    start();
    press(Qt::Key_A);capture();
    w.select(1,0);
    CHECK(!roll->armed() && !voiced(pull()) && !w.keyButton->isVisible());
    w.select(2,0);
    CHECK(!roll->armed());
    press(Qt::Key_K,true,false,Qt::ControlModifier);
    press(Qt::Key_K,false,false,Qt::ControlModifier);
    CHECK(roll->armed() && !roll->keys.owners[72]);
    press(Qt::Key_A);capture();
    w.seek(0);CHECK(!roll->keys.owners[60]);quiet();
    press(Qt::Key_A);capture();
    press(Qt::Key_Escape);
    CHECK(!roll->armed() && !voiced(pull()));
    w.keyAction->trigger();
    CHECK(roll->armed());
    press(Qt::Key_G);capture();
    w.changeView(View::Mixer);
    CHECK(!roll->armed() && !voiced(pull()));
    w.changeView(View::Piano);
    press(Qt::Key_E);
    CHECK(roll->tool==Roll::Erase);
    roll->changeTool(tool);
    CHECK(unchanged==w.song);
    std::cout<<"Russian keys, octave, repeat, focus, pointer ownership, touch layout, track/view/stop passed\n";
}
}
