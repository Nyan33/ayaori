// SPDX-License-Identifier: GPL-3.0-only
#include "audio.hpp"
#include "panel.hpp"
#include "preview.hpp"
#include <QApplication>
#include <QAbstractItemView>
#include <QComboBox>
#include <QPushButton>
#include <QSpinBox>
#include <QAbstractSlider>
#include <QTest>
#include <QDir>
#include <QTimer>
using namespace qa;
namespace {
void settle() {
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
}
template<class T> T* find(AyPanel& panel,QString label) {
    auto* widget=panel.findChild<T*>(label);
    if(!widget || !widget->isVisible()) throw std::runtime_error(("missing "+label).toStdString());
    return widget;
}
void click(AyPanel& panel,QString label) {
    auto* b=find<QPushButton>(panel,label);
    check(b->isEnabled(),"button unavailable");QTest::mouseClick(b,Qt::LeftButton);settle();
}
void capture(AyPanel& panel,QString dir,QString name,int w,int h) {
    panel.resize(w,h);settle();
    check(panel.width()==w && panel.height()==h,"layout exceeded target");
    auto shot=panel.grab().toImage();
    check(shot.width()==w && shot.height()==h,"bad capture dimensions");
    check(shot.save(dir+"/"+name+".png"),"capture error");
    std::cout<<name.toStdString()<<" "<<w<<" x "<<h<<'\n';
}
}
int main(int argc,char** argv) try {
    QApplication app(argc,argv);
    check(argc==3,"pass local package and proof directory");
    auto path=fs::canonical(argv[1]);
    Module m(path,readPin(path));
    bool nes=m.api->lane_count==5;
    QString dir=argv[2],name=m.api->name;
    check(QDir().mkpath(dir),"no output directory");
    AyPanel panel(m);
    U changes=0,stops=0,strikes=0;
    QByteArray heard;
    panel.changed=[&](auto&){++changes;};
    panel.stop=[&]{++stops;};
    panel.audition=[&](U key,bool riff) {
        ++strikes;
        Preview feed(m,panel.state(),panel.lane(),key,riff);
        heard.clear();
        while(feed.bytesAvailable()>0) {
            auto bytes=feed.read(529);
            check(!bytes.isEmpty(),"audio source stalled");
            heard.append(bytes);
        }
        check(heard.size()==(riff?86400:30000)*4 && std::any_of(heard.begin(),heard.end(),[](auto b){return b!=0;}),
            "silent or short cue");
    };
    panel.resize(780,730);panel.show();settle();
    if(!nes)check(find<QPushButton>(panel,"lane5")->text()=="DAC","channel 6 does not reflect PCM mode");
    auto initial=panel.state();
    click(panel,"preview");auto dry=heard;
    auto* slot=find<QComboBox>(panel,"cartridge");
    auto index=slot->findData(nes?4u:5u);
    check(index>0,"cartridge patch list");
    slot->setFocus();
    // Open the actual popup, keyboard-select a patch, then play the changed state.
    QTest::mouseClick(slot,Qt::LeftButton,Qt::NoModifier,{slot->width()-6,slot->height()/2});
    settle();
    check(slot->view()->isVisible(),"cartridge menu did not open");
    QTest::keyClick(slot->view(),Qt::Key_Home);
    for(int i=0;i<index;i++)QTest::keyClick(slot->view(),Qt::Key_Down);
    QTest::keyClick(slot->view(),Qt::Key_Return);
    settle();
    check(slot->currentIndex()==index && panel.state()!=initial && changes==1,"cartridge did not select");
    click(panel,"preview");check(heard!=dry,"cartridge did not change sound");
    auto patched=panel.state();
    auto* h=find<QAbstractSlider>(panel,"dial1");
    h->setFocus();QTest::keyClick(h,Qt::Key_Left);settle();
    check(h->value()==77 && changes==2,"keyboard dial");
    click(panel,"undo");check(panel.state()==patched,"undo knob");
    click(panel,"redo");check(panel.state()!=patched,"redo knob");
    click(panel,"undo");
    auto beforeDrag=changes;
    QTest::mousePress(h,Qt::LeftButton);
    QTest::mouseMove(h,{h->width()/2,h->height()/2+12});
    QTest::mouseMove(h,{h->width()/2,h->height()/2+25});
    QTest::mouseRelease(h,Qt::LeftButton,Qt::NoModifier,{h->width()/2,h->height()/2+25});
    settle();
    check(panel.state()!=patched && changes==beforeDrag+1,"drag must be one transaction");
    click(panel,"undo");check(panel.state()==patched,"undo whole drag");
    click(panel,"steps");
    auto* steps=find<QWidget>(panel,"macro");steps->setFocus();
    QTest::keyClick(steps,Qt::Key_Right);
    QTest::keyClick(steps,Qt::Key_Plus);settle();
    check(panel.state()!=patched,"step edit failed");
    click(panel,"undo");check(panel.state()==patched,"step undo");
    capture(panel,dir,name+"-steps",780,730);
    click(panel,"sound");
    capture(panel,dir,name+"-rack",620,560);
    capture(panel,dir,name+"-square",480,480);
    capture(panel,dir,name+"-narrow",360,620);
    click(panel,nes?"lane4":"lane5");
    check(panel.lane()==(nes?4u:5u),"sample channel");
    auto* keys=find<QWidget>(panel,"keys");
    auto previous=strikes;
    QTest::mouseClick(keys,Qt::LeftButton,Qt::NoModifier,{10,50});
    QTest::keyClick(keys,Qt::Key_A);
    check(strikes==previous+2,"keyboard audition");
    auto* sample=find<QPushButton>(panel,"sample");check(sample->isEnabled(),"sample slot");
    if(nes) {click(panel,"operators");check(find<QSpinBox>(panel,"param20")->value()==36,"sample pad");}
    else {
        click(panel,"lane0");click(panel,"operators");
        click(panel,"operator3");
        check(find<QSpinBox>(panel,"param52")->value()==7,"operator panel");
    }
    capture(panel,dir,name+(nes?"-pads":"-operators"),780,730);
    click(panel,"panic");check(stops==1,"panic");
    auto saved=panel.state();
    std::vector<uint8_t> corrupt(41,255);
    check(!panel.restore(corrupt) && panel.state()==saved,"bad preset");
    check(panel.restore(initial) && panel.state()==initial,"restore");
    for(U i=0;i<m.api->lane_count;i++){
        panel.select(i);settle();click(panel,"sound");click(panel,"steps");click(panel,"clock");
    }
    std::cout<<m.api->name<<" panel: cartridge, audio, keyboard, macro, drag, history, stop, all lanes OK\n";
    return 0;
} catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
