// SPDX-License-Identifier: GPL-3.0-only
#include "device_rack.hpp"
#include "audio_source.hpp"
#include "../studies.hpp"
#include "../tests/check.hpp"
#include <QApplication>
#include <QAbstractButton>
#include <QPainter>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QPixmap>
#include <QTest>
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static void floatOutput() {
    // A real backend can prefer float32 and request a partial frame. Verify
    // the assembled byte stream, including the leftover tail on each read.
    auto song=studies();
    ui::AudioSource source(44100,QAudioFormat::Float);
    source.transport.publish(song);
    source.transport.play();
    Stream reference(song,44100);
    std::array<float,8192> expected{},actual{};
    reference.render(0,4096,expected.data());
    for (auto& sample:expected) sample=std::clamp(sample,-1.f,1.f);
    char* out=reinterpret_cast<char*>(actual.data());
    for (size_t n=0;n<sizeof(actual);) {
        const auto size = std::min(sizeof(actual)-n,n%488+1);
        CHECK(source.read(out+n,qint64(size))==qint64(size));
        n+=size;
    }
    CHECK(actual==expected && source.transport.tick()==reference.plan.clock.tick(4096));
}

static void pump() {
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
    QApplication::processEvents();
}
static QWidget* control(QWidget& parent, QString name) {
    auto* w = parent.findChild<QWidget*>(name);
    CHECK(w && w->isVisible() && w->isEnabled());
    return w;
}
static void click(QWidget& parent, QString name) {
    QTest::mouseClick(control(parent,name),Qt::LeftButton);
    pump();
}
// Render the pressed control and independently project the baked image
// onto the same (fixed) socket. A resized copy of the idle asset fails.
static void pressTravel(QWidget& rack,QString name,QString path) {
    auto* button=qobject_cast<QAbstractButton*>(control(rack,name));
    CHECK(button && button->cursor().shape()==Qt::ArrowCursor);
    const auto size=button->size();
    auto idle=button->grab().toImage();
    QTest::mousePress(button,Qt::LeftButton);
    pump();
    const auto down=button->grab().toImage();
    CHECK(button->isDown() && down!=idle && size==button->size());
    QImage expected(down.size(),QImage::Format_ARGB32_Premultiplied);
    expected.setDevicePixelRatio(down.devicePixelRatio());
    expected.fill(Qt::transparent);
    QPainter p(&expected);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(button->rect(),QPixmap(":/ayaori/devices/"+path+"-down.png"));
    p.end();
    int opaque=0,matches=0;
    for(int y=4;y<down.height()-4;++y)for(int x=4;x<down.width()-4;++x){
        const auto color=expected.pixelColor(x,y);
        if(color.alpha()!=255)continue;
        ++opaque;
        const auto actual=down.pixelColor(x,y);
        if(std::abs(color.red()-actual.red())<3 && std::abs(color.green()-actual.green())<3 &&
           std::abs(color.blue()-actual.blue())<3)++matches;
    }
    CHECK(opaque>100 && matches*100>opaque*95);
    // Releasing off the cap cancels, including with an enabled effect.
    QTest::mouseRelease(button,Qt::LeftButton,Qt::NoModifier,QPoint(-5,-5));
    pump();
    CHECK(!button->isDown() && size==button->size());
}
static void drag(QWidget* w,QPoint from,QPoint to) {
    QTest::mousePress(w,Qt::LeftButton,Qt::NoModifier,from);
    for (int i=1; i<=12; ++i) QTest::mouseMove(w,from+(to-from)*i/12);
    QTest::mouseRelease(w,Qt::LeftButton,Qt::NoModifier,to);
    pump();
}
static float feed(DeviceRack& rack, const Song& song) {
    Stream stream(song);
    std::array<float,1024> audio{};
    float gr = 0;
    for (int i = 0; i < 190; ++i) {
        stream.render(i*512,512,audio.data());
        rack.setMeters(stream.player.meters());
        gr = stream.player.meters().bus[Master].limitDb;
    }
    return gr;
}
int main(int argc, char** argv) {
    QApplication app(argc,argv);
    floatOutput();
    History history;
    history.song = studies();
    DeviceRack rack;
    int edits = 0, notes = 0;
    rack.setSession(&history,[&]{++edits;});
    rack.setAudition([&](int t,int p,int v){
        Cue c(history.song,t,p,v);
        CHECK(std::any_of(c.audio.begin(),c.audio.end(),[](float x){return x>.001f;}));
        ++notes;
    });
    rack.resize(620,800);
    rack.show();
    pump();
    const auto capture = [&](QString name) {
        pump();
        if (argc < 2) return;
        auto file = QDir(QCoreApplication::arguments().at(1)).filePath("Ayaori-"+name+".png");
        auto shot = rack.grab();
        CHECK(shot.width() >= 320 && shot.height() >= 480 && shot.save(file));
        std::cout << file.toStdString() << " " << rack.width() << "x" << rack.height() << "\n";
    };
    for (auto asset : {"power-on","power-off","sync-on","sync-off","dial","key-up","key-latched","key-down",
                      "power-on-down","power-off-down","sync-on-down","sync-off-down"}) {
        QPixmap p(QString(":/ayaori/devices/")+asset+".png");
        CHECK(!p.isNull() && p.hasAlphaChannel());
    }
    feed(rack,history.song);
    click(rack,"previousPreset");
    CHECK(history.song.rack.instruments[2].program == 0 && edits == 1);
    click(rack,"nextPreset");
    CHECK(history.song.rack.instruments[2].program == 7 && edits == 2);
    click(rack,"audition69");
    CHECK(notes == 1);
    capture("SoundFont");
    rack.showDevice(Page::Eq); pump();
    CHECK(rack.selectedPage() == Page::Eq);
    auto* graph = control(rack,"responsePlot");
    const auto before = history.song;
    int x = 37+int(std::lround((graph->width()-61)*std::log(1000./20)/std::log(1000.)));
    int y = 16+(graph->height()-43)/2;
    drag(graph,{x,y},{x-17,y-31});
    CHECK(edits==3 && history.song.rack.bus[2].firstOf<Equalizer>().bands[3].gainDb10 > 0);
    CHECK(history.undo() && history.song == before);
    CHECK(history.redo()); rack.refresh();
    capture("EQ");
    rack.showDevice(Page::Delay); pump();
    CHECK(rack.selectedPage() == Page::Delay);
    auto* knob = control(rack,"feedback");
    const auto initial = history.song;
    auto at = knob->rect().center();
    drag(knob,at,at-QPoint(0,39));
    CHECK(edits==4 && history.song.rack.bus[2].firstOf<Delay>().feedback > 32);
    CHECK(history.undo() && history.song == initial);
    CHECK(history.redo()); rack.refresh();
    capture("Delay");
    pressTravel(rack,"delaySync","sync-on");
    CHECK(history.song.rack.bus[2].firstOf<Delay>().sync);
    click(rack,"delaySync");
    pressTravel(rack,"delaySync","sync-off");
    CHECK(!history.song.rack.bus[2].firstOf<Delay>().sync);
    auto* freeTime = control(rack,"delayTime");
    QTest::keyClick(freeTime,Qt::Key_Up);
    CHECK(history.song.rack.bus[2].firstOf<Delay>().ms == 380);
    click(rack,"delaySync");
    click(rack,"pingPong");
    CHECK(!history.song.rack.bus[2].firstOf<Delay>().pingPong);
    click(rack,"pingPong");
    pressTravel(rack,"devicePower","power-on");
    CHECK(history.song.rack.bus[2].firstOf<Delay>().enabled);
    click(rack,"devicePower");
    pressTravel(rack,"devicePower","power-off");
    CHECK(!history.song.rack.bus[2].firstOf<Delay>().enabled);
    click(rack,"devicePower");
    rack.showDevice(Page::Room); pump(); capture("Room");
    rack.showDevice(Page::Utility); pump(); click(rack,"mono");
    CHECK(history.song.rack.bus[2].firstOf<Utility>().mono);
    click(rack,"mono");
    capture("Utility");
    rack.selectBus(Master); pump();
    CHECK(!rack.findChild<QWidget*>("tab_instrument")->isVisible());
    rack.showDevice(Page::Dynamics); pump();
    feed(rack,history.song);
    capture("Compressor");
    rack.showDevice(Page::Limiter); pump();
    auto* input = control(rack,"limitInput");
    QTest::mouseClick(input,Qt::RightButton);
    auto* box = input->findChild<QDoubleSpinBox*>("typeValue");
    CHECK(box);
    box->setValue(12);
    QTest::keyClick(box,Qt::Key_Return); pump();
    CHECK(history.song.rack.bus[Master].firstOf<Limiter>().inputDb10 == 120);
    const auto gr = feed(rack,history.song);
    CHECK(gr > .1);
    capture("Limiter");
    click(rack,"deviceReset");
    CHECK(history.song.rack.bus[Master].firstOf<Limiter>().inputDb10 == 0);
    rack.selectBus(2);
    CHECK(history.song.rack.bus[2].append(Fx::Dynamics));
    CHECK(history.song.rack.bus[2].append(Fx::Limiter));
    rack.refresh();
    pump();
    for (auto size : {QSize(320,480), QSize(480,480), QSize(360,620)}) {
        rack.resize(size);
        for (int i=0;i<7;++i) {
            const QString tab=QStringList{"instrument","utility","eq","delay","room","dynamics","limiter"}.at(i);
            rack.showDevice(Page(i)); pump();
            CHECK(rack.selectedPage()==Page(i));
            CHECK(rack.width() == size.width() && rack.height() == size.height());
            for (auto* child : rack.findChildren<QWidget*>()) {
                if (!child->isVisible() || child->isWindow()) continue;
                auto top = child->mapTo(&rack,QPoint(0,0));
                if (!rack.rect().contains(QRect(top,child->size()))) {
                    std::cerr << "outside: " << child->objectName().toStdString() << " " << tab.toStdString() << "\n";
                    return 2;
                }
            }
            if (QString(tab)=="delay") {
                const auto* division=control(rack,"noteDivision");
                const auto* ping=control(rack,"pingPong");
                const auto* sync=control(rack,"delaySync");
                CHECK(sync->geometry().right()<division->geometry().left());
                CHECK(division->geometry().right()<ping->geometry().left());
                CHECK(division->width()>=98);
            }
            if (size.width() == 320) capture(QString("Small-")+tab);
            if (size.width() == 360) capture("Narrow-"+QString(tab));
        }
    }
    std::cout << "Live rack passed: preset, cue, EQ drag, delay dial, sync, meter, reset, undo. "
              << "Limiter GR " << gr << " dB\n";
}
