// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "export.hpp"
#include "browser.hpp"
#include <QElapsedTimer>
#include <cmath>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QDialog>
#include <QLineEdit>
#include <QSlider>
#include <QPainter>
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QPushButton>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTouchEvent>
#include <QPointingDevice>
#include <cstdio>
#include <cstring>
#include <memory>

#include "automation_smoke.hpp"

namespace ui {
int playlistSmoke(Window&,const QString&);
int smoke(const QString& dir) {
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    CHECK(!QApplication::windowIcon().pixmap(32,32).isNull());
    CHECK(QImage(":/console/ayaori-knob.png").size()==QSize(1024,1024));
    QImage fader(":/console/branding/fader.png");
    CHECK(fader.size()==QSize(128,192) && fader.hasAlphaChannel() && fader.pixelColor(0,0).alpha()==0);
    CHECK(fader.pixelColor(64,96).red()>200 && fader.pixelColor(64,96).blue()<210);
    // Two full windows and the audio fixture (including their live queues)
    // can otherwise occupy a single large frame on the Windows GUI stack.
    for(bool fp:{false,true}){
        auto audioFixture=std::make_unique<Sound>(true,fp);
        auto& backend=*audioFixture;
        auto plan=compile(demo());
        std::array<float,8192> reference{};
        render(plan,0,4096,reference.data());
        backend.publish(std::move(plan));CHECK(backend.start());
        QByteArray received;
        int target=fp?32768:16384;
        constexpr int sizes[]={1,3,7,13,513,4097,199,8191};
        for(int i=0;received.size()<target;++i){
            auto n=std::min(qsizetype(sizes[i%8]),target-received.size());
            auto part=backend.read(n);CHECK(part.size()==n);received+=part;
        }
        CHECK(backend.position()==4096);
        for(int i=0;i<8192;++i){
            if(fp){
                float actual;std::memcpy(&actual,received.data()+4*i,4);
                CHECK(actual==std::clamp(reference[i],-1.f,1.f));
            }else{
                int16_t actual;std::memcpy(&actual,received.data()+2*i,2);
                CHECK(actual==quantize(reference[i]));
            }
        }
    }
    QTemporaryDir isolated;
    CHECK(isolated.isValid());
    const QString prefsPath=isolated.filePath("local/preferences.json");
    const QString library=isolated.filePath("Studio");
    for(auto folder:{"Bass","Drums","Keys","Percussion","Vocals"})CHECK(QDir().mkpath(library+"/"+folder));
    saveSong(demo(),pathOf(library+"/Night shuttle.ayaori"));
    auto kit=Song{};
    auto hit=[&](QString name,int pitch){
        kit.tracks[0].clips[0].notes={{kit.nextId++,0,PPQ,pitch,127}};
        auto p=compile(kit);
        p.frames=Rate*32/100;
        writeWav(p,pathOf(library+"/"+name));
    };
    hit("Kick_03.WAV",36);hit("Hat_closed.wav",42);hit("Snare_dry.wav",38);
    QFile ignored(library+"/do-not-index.txt");
    CHECK(ignored.open(QIODevice::WriteOnly));ignored.close();
    auto sessionWindow=std::make_unique<Window>(true,prefsPath,library);
    auto& w=*sessionWindow;
    w.resize(1440,900);w.show();w.activateWindow();QApplication::processEvents();
    auto capture=[&](QString view){QApplication::processEvents();return w.grab().save(dir+"/"+view+".png");};
    CHECK(w.mode==View::Arrange && w.arrange->isVisible() && !w.mixer->isVisible());
    auto fresh=Song::blank(w.prefs.initialBpm);fresh.minimumTicks=0;
    CHECK(w.song==fresh && !w.roll->isVisible());
    CHECK(w.arrange->rows.empty() && capture("blank"));
    CHECK(!playlistSmoke(w,dir));
    auto b=w.browser;
    auto visibleFile=[&](QString name)->QModelIndex{
        for(int i=0;i<b->filtered->rowCount(b->view->rootIndex());++i){
            auto idx=b->filtered->index(i,0,b->view->rootIndex());
            if(idx.data().toString()==name)return idx;
        }
        return {};
    };
    QEventLoop loaded;
    QObject::connect(b->fs,&QFileSystemModel::directoryLoaded,&loaded,[&](QString dir){
        if(dir==library)loaded.quit();
    });
    QTimer::singleShot(3000,&loaded,&QEventLoop::quit);
    if(!visibleFile("Kick_03.WAV").isValid())loaded.exec();
    QApplication::processEvents();
    CHECK(b->isVisible() && visibleFile("Kick_03.WAV").isValid());
    CHECK(visibleFile("Night shuttle.ayaori").isValid() && !visibleFile("do-not-index.txt").isValid());
    b->search->setText("kick_0");
    CHECK(!visibleFile("Night shuttle.ayaori").isValid() && visibleFile("Kick_03.WAV").isValid());
    b->search->clear();
    b->favorite->click();CHECK(b->stars==QStringList{library});
    b->view->setCurrentIndex(visibleFile("Drums"));key(*b->view,Qt::Key_Return);
    CHECK(b->current.endsWith("Drums"));b->back->click();CHECK(b->current==library);
    b->view->setCurrentIndex(visibleFile("Night shuttle.ayaori"));key(*b->view,Qt::Key_Return);
    CHECK(w.file==library+"/Night shuttle.ayaori");
    key(w,Qt::Key_B,Qt::ControlModifier);CHECK(!b->isVisible());w.browseButton->click();CHECK(b->isVisible());
    tap(w.arrange,w.arrange->cell(1,1).center());
    CHECK(w.track==1&&w.slot==1);
    sendMouse(w.arrange,w.arrange->cell(2,0).center(),QEvent::MouseButtonDblClick);
    QApplication::processEvents();
    CHECK(w.mode==View::Piano && w.track==2 && !w.arrange->isVisible()&&!b->isVisible());
    key(w,Qt::Key_F7);CHECK(w.mode==View::Arrange && w.arrange->isVisible());
    key(w,Qt::Key_N,Qt::ControlModifier);CHECK(w.song.bpm==120);
    CHECK(w.arrange->rows.empty() && !w.rollBox->isVisible());
    w.edit([&]{w.activateTrack(1,"Bass");});
    sendMouse(w.arrange,w.arrange->cell(1,0).center(),QEvent::MouseButtonDblClick);
    CHECK(w.mode==View::Piano && w.roll->isVisible());
    CHECK(w.track==1&&w.slot==0 && !w.duplicateAction->isEnabled());
    for(int i=0;i<4;i++)tap(w.roll,w.roll->noteRect({0,i*16*Step,Step,39+i,96}).center());
    auto four=w.clip();CHECK(four.notes.size()==4 && w.duplicateAction->isEnabled());
    key(w,Qt::Key_D,Qt::ControlModifier|Qt::ShiftModifier);
    CHECK(w.slot==1 && w.clip().notes.size()==4 && w.clip().id!=four.id);
    for(int i=0;i<4;i++)CHECK(w.clip().notes[i].id!=four.notes[i].id);
    auto ending=w.roll->noteRect(w.clip().notes.back()).center();
    auto high=w.roll->noteRect({0,48*Step,4*Step,47,96}).center();
    drag(w.roll,ending,high);
    CHECK(w.clip().notes.back().pitch==47 && w.song.tracks[1].clips[0]==four);
    auto bass=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.clip().notes.back().pitch==42);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==bass);
    CHECK(w.saveAs(isolated.filePath("bass.ayaori")));
    QFile damaged(isolated.filePath("damaged.ayaori"));
    CHECK(damaged.open(QIODevice::WriteOnly));damaged.write("{");damaged.close();
    w.openFile(damaged.fileName());CHECK(w.song==bass && w.file.endsWith("bass.ayaori"));
    CHECK(!w.saveAs(damaged.fileName()) && w.file.endsWith("bass.ayaori"));
    CHECK(readSong(pathOf(w.file))==bass);
    w.openFile(library+"/Night shuttle.ayaori");
    CHECK(w.song==demo());w.select(2,0);w.changeView(View::Piano);
    auto before=w.song;
    auto where=w.roll->noteRect({0,5*Step,Step,55,96}).center();
    tap(w.roll,where);
    CHECK(w.clip().notes.size()==before.tracks[2].clips[0].notes.size()+1);
    CHECK(w.clip().notes.back().pitch==55 && w.clip().notes.back().tick==5*Step);
    auto changed=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==before);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==changed);
    CHECK(w.saveAs(dir+"/night.ayaori"));
    w.load(Song{});w.openFile(dir+"/night.ayaori");CHECK(w.song==changed && w.track==0);
    w.select(2,0);
    tap(w.play,w.play->rect().center());CHECK(w.sound.playing());
    std::array<float,1024> audio{};
    w.sound.pull(audio.data(),512);CHECK(w.sound.position()==512&&w.sound.getPeak()>0);
    key(w,Qt::Key_Space);CHECK(!w.sound.playing());
    w.changeView(View::Piano);
    w.seek(7*PPQ+Step);tap(w.roll,w.roll->noteRect(w.clip().notes[5]).center());
    w.changeView(View::Arrange);
    w.sound.stop();w.sound.pull(audio.data(),512);w.seek(7*PPQ+Step);
    auto frozen=w.song;int frozenTick=w.tick();
    b->view->setCurrentIndex(visibleFile("Snare_dry.wav"));
    b->view->setCurrentIndex(visibleFile("Kick_03.WAV"));
    auto waitForSample=[&]{
        QElapsedTimer wait;wait.start();
        while(!b->sample && wait.elapsed()<3000){
            QEventLoop interval;QTimer::singleShot(5,&interval,&QEventLoop::quit);interval.exec();
        }
        return bool(b->sample);
    };
    CHECK(waitForSample()&&b->sample->frames()==Rate*32/100);
    CHECK(*b->sample==*readWav(pathOf(library+"/Kick_03.WAV")));
    tap(b->listen,b->listen->rect().center());CHECK(w.sound.previewing());
    for(int i=0;i<8;i++)w.sound.pull(audio.data(),512);
    CHECK(w.sound.previewPosition()==4096 && w.tick()==frozenTick && w.song==frozen);
    CHECK(std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.001f;}));
    b->syncPreview();CHECK(capture("arrangement"));
    b->listen->click();CHECK(!w.sound.previewing());
    w.sound.pull(audio.data(),512);CHECK(std::all_of(audio.begin(),audio.end(),[](float v){return v==0;}));
    b->autoListen->click();CHECK(w.sound.previewing());
    for(int i=0;i<33;i++)w.sound.pull(audio.data(),512);
    CHECK(!w.sound.previewing() && w.song==frozen && w.tick()==frozenTick);
    tap(b->assign,b->assign->rect().center());
    CHECK(w.track==3 && w.song.tracks[3].sample.data && w.song.tracks[2]==frozen.tracks[2]);
    w.undo();CHECK(w.song==frozen);
    b->activate(visibleFile("Kick_03.WAV"));
    CHECK(w.track==3 && w.song.tracks[3].sample.data && w.song.tracks[2]==frozen.tracks[2]);
    w.undo();CHECK(w.song==frozen);
    b->attach(2); // An explicit existing destination, as in a confirmed drop.
    CHECK(w.song.tracks[2].sample.data && w.history.canUndo());
    auto sampled=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==frozen);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==sampled);
    const auto samplePath=isolated.filePath("sampler.ayaori");
    CHECK(w.saveAs(samplePath));
    auto moved=isolated.filePath("moved.ayaori");
    CHECK(QFile::copy(samplePath,moved));
    CHECK(QFile::rename(library+"/Kick_03.WAV",library+"/Relocated.wav"));
    w.load(Song{});w.openFile(moved);
    CHECK(w.song==sampled && w.song.tracks[2].sample.data);
    std::array<float,2048> expected{},actual{};
    renderTrack(compile(sampled),2,0,1024,expected.data());
    renderTrack(compile(w.song),2,0,1024,actual.data());
    CHECK(expected==actual && std::any_of(actual.begin(),actual.end(),[](float v){return v!=0.f;}));
    w.load(changed);w.seek(7*PPQ+Step);
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano && capture("piano"));
    key(w,Qt::Key_F6);CHECK(w.mode==View::Arrange&&w.arrange->isVisible());
    key(w,Qt::Key_F9);CHECK(w.mode==View::Mixer&&w.mixer->isVisible()&& !w.roll->isVisible());
    auto gain=w.findChild<QSlider*>("gain0");
    auto balance=w.findChild<QSlider*>("balance2");
    auto master=w.findChild<QSlider*>("gain"+QString::number(devices::Master));
    CHECK(gain&&balance&&master&&gain->isVisible()&&master->isVisible());
    CHECK(w.sound.monitor.focus==devices::Master && w.mixer->selectedBus()==devices::Master);
    auto centre=[](QWidget* x){return x->rect().center();};
    auto railAt=[](QWidget* x,int amount){return QPoint(x->width()/2,x->height()*amount/100);};
    drag(gain,railAt(gain,20),railAt(gain,34));
    CHECK(w.song.tracks[0].gain<changed.tracks[0].gain && w.song.tracks[0].gain>0);
    auto quieter=w.song;
    w.undo();CHECK(w.song==changed);w.undo(true);CHECK(w.song==quieter);
    drag(balance,centre(balance),centre(balance)-QPoint(0,29));
    CHECK(w.song.tracks[2].balance>50 && w.song.tracks[2].balance<100);
    auto wider=w.song;
    sendMouse(master,railAt(master,13),QEvent::MouseButtonPress);
    sendMouse(master,railAt(master,42),QEvent::MouseMove);
    CHECK(w.song==wider);
    key(w,Qt::Key_Escape);CHECK(w.mode==View::Mixer && w.song==wider && master->value()==100);
    sendMouse(master,railAt(master,42),QEvent::MouseButtonRelease);
    drag(master,railAt(master,6),railAt(master,15));
    CHECK(w.song.master>0 && w.song.master<100 && w.song.tracks[2].balance==wider.tracks[2].balance);
    auto mixed=w.song;
    CHECK(w.saveAs(isolated.filePath("studio-mix.ayaori")));
    CHECK(readSong(pathOf(w.file))==mixed);
    auto silence=w.findChild<QPushButton*>("mute1");CHECK(silence);
    silence->click();CHECK(w.song.tracks[1].mute);w.undo();CHECK(w.song==mixed);
    w.sound.stop();w.sound.collect();w.sound.pull(audio.data(),512);w.sound.collect();
    w.seek(8*PPQ-PPQ/3);CHECK(w.sound.start());
    for(int i=0;i<21;++i){
        w.sound.pull(audio.data(),512);if(i%3==2)w.refresh();
    }
    w.refresh();
    for(int i:{0,1,2,devices::Master})CHECK(w.mixer->peak(i,0)>0 && w.mixer->peak(i,1)>0);
    auto scope=w.findChild<QToolButton*>("showAnalysis");
    CHECK(scope && scope->isVisible());
    scope->click();QApplication::processEvents();
    CHECK(capture("mixer"));
    w.resize(860,548);QApplication::processEvents();
    CHECK(gain->isVisible() && master->isVisible() && !w.findChild<QComboBox*>("monitorBus")->isVisible());
    CHECK(capture("mixer-compact"));
    auto selected=w.findChild<QPushButton*>("bus1");CHECK(selected);
    selected->click();CHECK(w.mixer->selectedBus()==1 && w.sound.monitor.focus==1);
    CHECK(master->isVisible() && selected->isVisible() && w.findChild<QComboBox*>("monitorBus")->isVisible());
    w.resize(1440,900);QApplication::processEvents();CHECK(gain->isVisible());
    auto hold=w.findChild<QCheckBox*>("holdAnalyzer");
    CHECK(hold);hold->click();CHECK(hold->isChecked());
    w.stop();auto reset=w.findChild<QPushButton*>("resetPeaks");CHECK(reset);reset->click();
    CHECK(w.mixer->peak(devices::Master,0)==0 && w.mixer->peak(devices::Master,1)==0);
    w.undo();CHECK(w.song==wider);w.undo();CHECK(w.song==quieter);w.undo();CHECK(w.song==changed);
    w.activateWindow();w.setFocus();QApplication::processEvents();
    key(w,Qt::Key_Escape);CHECK(w.mode==View::Arrange);
    for(auto button:w.findChildren<QToolButton*>())if(dynamic_cast<Button*>(button))CHECK(!button->accessibleName().isEmpty());
    auto meterEdit=[&](bool start,int n,int d){
        w.activateWindow();w.setFocus();QApplication::processEvents();
        QTimer::singleShot(0,&w,[=]{
            auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            dialog->findChild<QSpinBox*>("numerator")->setValue(n);
            auto denominator=dialog->findChild<QComboBox*>("denominator");
            denominator->setCurrentIndex(denominator->findData(d));
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        if(start)key(w,Qt::Key_Return,Qt::AltModifier);
        else tap(w.arrange,QPoint(w.arrange->cell(0,1).x(),14),Qt::RightButton);
        w.activateWindow();w.setFocus();QApplication::processEvents();
    };
    meterEdit(true,6,8);CHECK(w.song.meter.at(0).numerator==6);
    meterEdit(false,3,4);CHECK(w.song.meter.points.size()==2 && w.song.meter.at(ClipTicks).numerator==3);
    CHECK(capture("markers"));
    key(w,Qt::Key_Z,Qt::ControlModifier);key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(w.song==changed && w.track==1);
    // Inspecting a mixer channel selects its source. Return to the Lead
    // we started editing instead of using the Bass selected above.
    tap(w.arrange,w.arrange->cell(2,0).center());
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano && w.track==2);
    auto note=w.clip().notes.back();
    auto r=w.roll->noteRect(note);auto dx=w.roll->gridRect().width()/64;
    auto press=r.center();
    drag(w.roll,press,press+QPoint(dx*2,0));CHECK(w.clip().notes.back().tick==note.tick+2*Step);
    CHECK(w.roll->cursor().shape()==Qt::ArrowCursor);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    auto edge=QPoint(r.right()-1,r.center().y());
    drag(w.roll,edge,edge+QPoint(dx*2,0));CHECK(w.clip().notes.back().length==note.length+2*Step);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    int vx=r.x()+3;
    drag(w.roll,QPoint(vx,w.roll->height()-52),QPoint(vx,w.roll->height()-19));
    CHECK(w.clip().notes.back().velocity<40);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    drag(w.roll,press,press+QPoint(dx*5,-1),Qt::ControlModifier);
    CHECK(w.clip().notes.size()==changed.tracks[2].clips[0].notes.size()+1);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    tap(w.roll,press);key(*w.roll,Qt::Key_Up);CHECK(w.clip().notes.back().pitch==note.pitch+1);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    key(w,Qt::Key_C,Qt::ControlModifier);w.seek(8*PPQ);key(w,Qt::Key_V,Qt::ControlModifier);
    CHECK(w.clip().notes.back().tick==8*PPQ);key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    // Idle tools are the system pointer; only a real editing affordance
    // such as a note edge or velocity handle can change its shape.
    for(const auto tool:{Roll::Select,Roll::Draw,Roll::Erase,Roll::Glide}){
        w.roll->changeTool(tool);
        w.roll->updatePointer(w.roll->gridRect().center());
        CHECK(w.roll->cursor().shape()==Qt::ArrowCursor);
    }
    w.roll->changeTool(Roll::Draw);
    w.roll->updatePointer(edge);CHECK(w.roll->cursor().shape()==Qt::SizeHorCursor);
    for(auto mod:{Qt::ControlModifier,Qt::ShiftModifier}){
        w.roll->updatePointer(edge,mod);CHECK(w.roll->cursor().shape()==Qt::ArrowCursor);
    }
    w.roll->updatePointer(QPoint(vx,w.roll->height()-52));CHECK(w.roll->cursor().shape()==Qt::SizeVerCursor);
    w.roll->updatePointer(press);CHECK(w.roll->cursor().shape()==Qt::ArrowCursor);
    w.select(2,0);
    auto sourceRect=w.roll->gridRect();
    tap(w.roll,QPoint(sourceRect.left()+sourceRect.width()/2,9),Qt::RightButton);
    CHECK(w.song.tracks[2].placements[0].source==8*PPQ);
    key(w,Qt::Key_F7);
    auto area=w.arrange->cell(2,0);
    int endX=w.arrange->left()+(w.arrange->width()-w.arrange->left())*5/8;
    drag(w.arrange,QPoint(area.right()-1,area.center().y()),QPoint(endX,area.center().y()));
    CHECK(w.song.tracks[2].placements[0].length==20*PPQ);
    CHECK(w.song.tracks[2].clips==changed.tracks[2].clips);
    auto cycled=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song.tracks[2].placements[0].length==ClipTicks);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==cycled);
    w.seek(17*PPQ);CHECK(w.roll->localTime()==PPQ);
    auto cyclePath=isolated.filePath("cycles.ayaori");
    CHECK(w.saveAs(cyclePath));w.load(Song{});w.openFile(cyclePath);CHECK(w.song==cycled);
    w.seek(17*PPQ);CHECK(capture("patterns"));
    // Place points at bar 5 in an explicit eight-bar selection. A fresh
    // clip without a ruler selection now covers only one bar.
    auto eightBars=std::make_unique<Song>(changed);
    eightBars->cycle={0,SongTicks};w.load(*eightBars);
    auto editCurve=[&](int lane,int middle,bool accept){
        const auto target=lane==0?Tempo:Target{Param::Gain,(lane+1)/2};
        w.automation(target);
        auto* clip=w.song.find(target);
        const bool ok=clip && workflow::addAutomationPoint(w,clip->id,5,middle,accept);
        w.activateWindow();w.setFocus();QApplication::processEvents();
        return ok;
    };
    CHECK(editCurve(0,143,false) && w.song.find(Tempo)->keys.size()==2);
    w.undo();CHECK(w.song==*eightBars);
    CHECK(editCurve(0,143,true) && w.song.value(Tempo,ClipTicks)==143);
    CHECK(editCurve(1,38,true) && editCurve(3,60,true) && editCurve(5,93,true));
    auto curveBefore=w.song;
    const auto* tempoCurve=w.song.find(Tempo);
    auto p0=w.arrange->automationPoint(tempoCurve->id,tempoCurve->keys[1]);
    auto p1=w.arrange->automationPoint(tempoCurve->id,{12*PPQ,167,false});
    drag(w.arrange,p0,p1);
    CHECK(w.song.find(Tempo)->keys[1].tick==12*PPQ && std::abs(w.song.find(Tempo)->keys[1].value-167)<2);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==curveBefore);
    w.seek(7*PPQ);CHECK(capture("automation"));w.load(changed);w.changeView(View::Arrange);
    bool settingsShot=false;
    bool exportShot=false;
    CHECK(w.saveAs(isolated.filePath("Night shuttle.ayaori")));
    const auto stemFolder=isolated.filePath("Night shuttle - Stems");
    auto exporter=w.findChild<QAction*>("fileExport");
    CHECK(exporter && w.fileMenu->actions().contains(exporter));
    QTimer watchdog;watchdog.setSingleShot(true);
    QObject::connect(&watchdog,&QTimer::timeout,&w,[&]{
        if(auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();
    });
    watchdog.start(12000);
    QTimer::singleShot(0,&w,[&]{
        auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        d->findChild<QComboBox*>("source")->setCurrentIndex(1);
        d->findChild<QComboBox*>("format")->setCurrentIndex(2);
        d->findChild<QComboBox*>("range")->setCurrentIndex(2);
        d->findChild<QSpinBox*>("firstBar")->setValue(2);d->findChild<QSpinBox*>("lastBar")->setValue(4);
        auto path=d->findChild<QLineEdit*>("destination");
        path->setText("Night shuttle - Stems");path->setCursorPosition(0);
        d->adjustSize();QApplication::processEvents();
        exportShot=d->grab().save(dir+"/export-stems.png");
        d->findChild<QPushButton*>("render")->click();
    });
    exporter->trigger();watchdog.stop();
    CHECK(exportShot && w.status->text().startsWith("Exported ") && w.song==changed);
    for(auto name:{"/01 Drums.wav","/02 Bass.wav","/03 Lead.wav"}){
        auto audio=readWav(pathOf(stemFolder+name));
        CHECK(audio->rate==48000 && audio->pcm.size()==size_t(2*(w.clock.frame(16*PPQ)-w.clock.frame(4*PPQ))));
    }
    w.activateWindow();w.setFocus();QApplication::processEvents();
    bool midiShot=false;
    const auto midiFile=isolated.filePath("Night shuttle.mid");
    watchdog.start(12000);
    QTimer::singleShot(0,&w,[&]{
        auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto format=d->findChild<QComboBox*>("exportType");
        auto source=d->findChild<QComboBox*>("source");
        source->setCurrentIndex(1);format->setCurrentIndex(1);
        d->adjustSize();QApplication::processEvents();
        bool correct=source->currentData().toInt()==-1 && source->findData(int(ayaori::Bus::Stems))<0
            && !d->findChild<QComboBox*>("sampleRate")->isVisible()
            && !d->findChild<QComboBox*>("channels")->isVisible();
        d->findChild<QLineEdit*>("destination")->setText("Night shuttle.mid");
        midiShot=correct && d->grab().save(dir+"/export-midi.png");
        d->findChild<QPushButton*>("render")->click();
    });
    key(w,Qt::Key_R,Qt::ControlModifier|Qt::ShiftModifier);
    watchdog.stop();
    CHECK(midiShot && w.status->text().startsWith("Exported ") && w.song==changed);
    QFile midi(midiFile);CHECK(midi.open(QIODevice::ReadOnly));
    CHECK(midi.read(14).toHex()=="4d546864000000060001000403c0");
    midi.close();
    QFile proof(dir+"/night.mid");
    CHECK(proof.open(QIODevice::WriteOnly) && midi.open(QIODevice::ReadOnly));
    CHECK(proof.write(midi.readAll())==midi.size());proof.close();
    w.activateWindow();w.setFocus();QApplication::processEvents();
    auto configure=[&](bool accept){
        w.activateWindow();w.setFocus();QApplication::processEvents();
        QTimer::singleShot(0,&w,[&,accept]{
            auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            settingsShot=d->grab().save(dir+"/preferences.png");
            auto buffer=d->findChild<QComboBox*>("buffer");
            buffer->setCurrentIndex(buffer->findData(512));
            d->findChild<QCheckBox*>("audition")->setChecked(false);
            d->findChild<QTabWidget*>()->setCurrentIndex(1);
            d->findChild<QComboBox*>("snap")->setCurrentIndex(1);
            d->findChild<QSpinBox*>("velocity")->setValue(84);
            d->findChild<QSpinBox*>("defaultBpm")->setValue(143);
            d->findChild<QCheckBox*>("ghosts")->setChecked(false);
            d->findChild<QCheckBox*>("touch")->setChecked(true);
            d->findChild<QDialogButtonBox*>()->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
        });
        key(w,Qt::Key_Comma,Qt::ControlModifier);
        w.activateWindow();w.setFocus();QApplication::processEvents();
    };
    configure(false);CHECK(settingsShot&&w.prefs==Preferences{}&&!QFile::exists(prefsPath));
    configure(true);CHECK(w.sound.requestedBuffer()==512 && !w.prefs.audition && !w.roll->ghost);
    CHECK(w.roll->snapTicks()==2*Step && w.roll->velocity==84 && w.song==changed);
    CHECK(w.prefs.touch && !w.roll->isVisible() && w.arrange->isVisible());
    w.resize(1136,710);w.seek(7*PPQ);QApplication::processEvents();
    auto focus=visibleFile("Night shuttle.ayaori");
    CHECK(focus.isValid());b->view->setCurrentIndex(focus);QApplication::processEvents();
    CHECK(b->view->visualRect(focus).height()>=44 && w.play->size()==QSize(44,44));
    CHECK(capture("touch-arrange"));
    auto tile=w.arrange->cell(2,0);
    int end=w.arrange->left()+(w.arrange->width()-w.arrange->left())*5/8;
    drag(w.arrange,{tile.right()-14,tile.center().y()},{end,tile.center().y()});
    CHECK(w.song.tracks[2].placements[0].length==20*PPQ);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    sendMouse(w.arrange,w.arrange->cell(2,0).center(),QEvent::MouseButtonDblClick);
    QApplication::processEvents();
    CHECK(w.roll->isVisible() && w.roll->rows==16 && !w.arrange->isVisible() && !b->isVisible());
    int pitch=w.roll->bases[2];auto grid=w.roll->gridRect();
    int scroll=grid.height()*3/w.roll->rows;
    drag(w.roll,{32,170},{32,170+scroll});
    CHECK(w.roll->bases[2]==pitch+3 && w.song==changed);
    drag(w.roll,{32,170+scroll},{32,170});
    CHECK(w.roll->bases[2]==pitch && w.song==changed);
    CHECK(capture("touch-piano"));
    // Send real Qt touch sequences, not mouse clicks standing in for pinch.
    QPointingDevice pad("Touch fixture",901,QInputDevice::DeviceType::TouchScreen,
                        QPointingDevice::PointerType::Finger,QInputDevice::Capability::Position,5,0);
    using State=QEventPoint::State;
    auto contact=[&](int id,QPoint p,State s){
        return QEventPoint(id,s,w.roll->mapTo(&w,p),w.roll->mapToGlobal(p));
    };
    auto send=[&](QEvent::Type kind,QList<QEventPoint> points){
        QTouchEvent ev(kind,&pad,Qt::NoModifier,points);
        QApplication::sendEvent(w.roll,&ev);
        return ev.isAccepted();
    };
    auto a=w.roll->noteRect({0,2*Step,Step,pitch+2,84}).center();
    auto other=a+QPoint(160,0);auto spread=a+QPoint(280,0);
    CHECK(send(QEvent::TouchBegin,{contact(1,a,State::Pressed)}) && w.roll->drag);
    CHECK(send(QEvent::TouchUpdate,{contact(1,a,State::Stationary),contact(2,other,State::Pressed)}));
    CHECK(!w.roll->drag && w.roll->pinch);
    CHECK(send(QEvent::TouchUpdate,{contact(1,a,State::Stationary),contact(2,spread,State::Updated)}));
    CHECK(w.roll->rows<16);
    CHECK(send(QEvent::TouchUpdate,{contact(1,a,State::Stationary),contact(2,spread,State::Released)}));
    CHECK(send(QEvent::TouchEnd,{contact(1,a,State::Released)}));
    CHECK(!w.roll->drag && !w.roll->pinch && w.song==changed && !w.history.canUndo());
    auto mark=w.roll->noteRect({0,0,Step,w.roll->bases[2]+2,84}).center();
    CHECK(send(QEvent::TouchBegin,{contact(1,mark,State::Pressed)}) && w.roll->drag);
    CHECK(send(QEvent::TouchCancel,{}));
    CHECK(!w.roll->drag && w.song==changed);
    CHECK(send(QEvent::TouchBegin,{contact(1,mark,State::Pressed)}));
    CHECK(send(QEvent::TouchEnd,{contact(1,mark,State::Released)}));
    CHECK(w.clip().notes.size()==changed.tracks[2].clips[0].notes.size()+1);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==changed);
    w.resize(820,520);QApplication::processEvents();
    CHECK(w.touchMenu->isVisible() && !w.menus->isVisible() && w.touchMenu->menu()->actions().size()==6);
    CHECK(w.views[3]->mapTo(&w,w.views[3]->rect().topRight()).x()<w.width());
    w.views[0]->click();QApplication::processEvents();
    CHECK(w.arrange->isVisible() && !w.roll->isVisible());
    CHECK(capture("touch-small"));
    key(w,Qt::Key_N,Qt::ControlModifier);CHECK(w.song.bpm==143);
    {
        auto reopenedWindow=std::make_unique<Window>(true,prefsPath,library);
        auto& restarted=*reopenedWindow;
        CHECK(restarted.browser->stars.contains(library));
        CHECK(restarted.prefs==w.prefs && restarted.roll->snapTicks()==2*Step && !restarted.roll->ghost);
        CHECK(restarted.sound.requestedBuffer()==512 && restarted.song.bpm==143);
        CHECK(restarted.prefs.touch && restarted.rollBox->isHidden());
        restarted.applyPreferences(Preferences{});
        CHECK(restarted.roll->rows==25 && restarted.rollBox->isHidden() && !restarted.play->isHidden());
    }
    QFile settingsFile(prefsPath);
    auto replace=[&](QByteArray bytes){
        if(!settingsFile.open(QIODevice::WriteOnly|QIODevice::Truncate))return false;
        bool ok=settingsFile.write(bytes)==bytes.size();settingsFile.close();return ok;
    };
    CHECK(replace(R"({"version":1,"bufferFrames":-4,"snap":99,"newBpm":900,"velocity":"7"})"));
    CHECK(readPreferences(prefsPath)==Preferences{});
    CHECK(replace(R"({"version":88})"));
    CHECK(readPreferences(prefsPath)==Preferences{} && !writePreferences(prefsPath,w.prefs));
    CHECK(settingsFile.open(QIODevice::ReadOnly) && settingsFile.readAll()==R"({"version":88})");
    std::puts("Qt workflow: clip activation / note edit / undo-redo / save-reopen / transport / F7-F9 OK");
    return 0;
}

#ifdef AYAORI_HAS_NOTE_SLIDES
int slidesSmoke(const QString& dir){
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    Window w(true,tmp.filePath("preferences.json"),tmp.path());
    Song song;
    auto& notes=song.tracks[2].clips[0].notes;
    notes={{song.nextId++,0,4*PPQ,60,106},{song.nextId++,0,4*PPQ,55,80}};
    w.load(song);w.resize(1440,900);w.show();w.activateWindow();QApplication::processEvents();
    key(w,Qt::Key_F7);
    w.select(0,0);CHECK(w.slide->isVisible() && !w.slide->isEnabled());
    CHECK(w.slide->toolTip().contains("Unavailable"));
    w.select(2,0);CHECK(w.slide->isVisible() && w.slide->isEnabled());
    CHECK(w.slide->size()==w.pencil->size() && w.slide->text().isEmpty());
    CHECK(w.slide->accessibleName()=="Slide note (S)" && w.slide->toolTip().contains("Slide"));
    tap(w.slide,w.slide->rect().center());CHECK(w.roll->tool==Roll::Glide && w.slide->isChecked());
    tap(w.slide,w.slide->rect().center());CHECK(w.roll->tool==Roll::Draw && !w.slide->isChecked());
    tap(w.roll,w.roll->noteRect(notes[0]).center());
    key(*w.roll,Qt::Key_S);CHECK(w.roll->tool==Roll::Glide);
    auto point=[&](int step,int pitch){return w.roll->noteRect({0,step*Step,Step,pitch,0}).center();};
    drag(w.roll,point(4,64),point(11,67),Qt::AltModifier);
    const auto& edited=w.song.tracks[2].clips[0].notes;
    CHECK(edited[0].slides.size()==1 && edited[1].slides.empty() && edited[0].slides.front().pitch==67);
    CHECK(edited[0].slides.front().offset==PPQ && edited[0].slides.front().length==2*PPQ);
    auto plan=compile(w.song);
    CHECK(plan.events.size()==4 && plan.tones[0].glide && !plan.tones[1].glide);
    std::array<float,2048> a{},b{};
    render(compile(song),2*Rate-2048,1024,a.data());render(plan,2*Rate-2048,1024,b.data());
    CHECK(a!=b);
    CHECK(w.roll->hitSlide(point(6,67)) && !w.roll->hitSlide(point(6,64)));
    auto saved=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==song);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==saved);
    CHECK(w.saveAs(tmp.filePath("slides.ayaori")));
    w.load(Song{});w.openFile(tmp.filePath("slides.ayaori"));CHECK(w.song==saved);
    CHECK(w.song.tracks[2].clips[0].notes[1].slides.empty());
    key(w,Qt::Key_F7);
    w.select(2,0);
    // Hit the slide instead of its owner, both with the regular pointer and
    // the slide tool. The press position within the rectangle is preserved.
    key(*w.roll,Qt::Key_V);
    drag(w.roll,point(6,67),point(8,66));
    CHECK(w.clip().notes[0].slides[0].offset==6*Step && w.clip().notes[0].slides[0].pitch==66);
    auto edge=w.roll->slideRect(w.clip().notes[0],0);
    drag(w.roll,QPoint(edge.right()-2,edge.center().y()),point(15,66));
    CHECK(w.clip().notes[0].slides[0].length==10*Step);
    CHECK(w.clip().notes[0].tick==0 && w.clip().notes[0].length==16*Step && w.clip().notes[1]==notes[1]);
    const auto stretched=w.song;
    tap(w.roll,point(7,66),Qt::RightButton);CHECK(w.song==stretched);
    key(*w.roll,Qt::Key_B);
    tap(w.roll,point(7,66),Qt::RightButton);CHECK(w.song==song);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.clip().notes[0].slides.size()==1);
    key(w,Qt::Key_Z,Qt::ControlModifier);key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==saved);
#ifdef AYAORI_HAS_SLIDE_EXPRESSION
    bool editedProps=false;
    QTimer::singleShot(0,&w,[&]{
        auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto fill=[&](QString id,int value){
            auto toggle=d->findChild<QCheckBox*>(id+"Use");
            auto spin=d->findChild<QSpinBox*>(id);
            if(!toggle || !spin || toggle->isChecked() || spin->isEnabled())return false;
            toggle->click();spin->setValue(value);
            return spin->value()==value && spin->isEnabled();
        };
        editedProps=fill("fine",35) && fill("pan",-24) && fill("volume",74)
                    && d->grab().save(dir+"/slide-properties.png");
        d->accept();
    });
    sendMouse(w.roll,point(5,67),QEvent::MouseButtonDblClick);
    CHECK(editedProps);
    auto target=w.clip().notes[0].slides.front();
    CHECK(target.pitch==67 && target.fine==35 && target.pan==-24 && target.volume==74);
    CHECK(w.clip().notes[0].velocity==106 && w.clip().notes[1]==notes[1]);
    auto expression=w.song;
    auto expressive=compile(expression);
    CHECK(expressive.events.size()==4 && expressive.tones[0].glide && !expressive.tones[1].glide);
    render(expressive,2*Rate-2048,1024,a.data());CHECK(a!=b);
    CHECK(w.saveAs(tmp.filePath("expression.ayaori")));
    CHECK(readSong(pathOf(w.file))==expression);
    bool keep=false;
    QTimer::singleShot(0,&w,[&]{
        auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        for(auto id:{"pitchUse","fineUse","volumeUse"})d->findChild<QCheckBox*>(id)->click();
        d->findChild<QSpinBox*>("pan")->setValue(0);
        keep=d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled();
        d->accept();
    });
    sendMouse(w.roll,point(5,67),QEvent::MouseButtonDblClick);
    auto panOnly=w.clip().notes[0].slides.front();
    CHECK(keep && panOnly.pitch==-1 && !panOnly.fine && panOnly.pan==0 && !panOnly.volume);
    CHECK(w.roll->hitSlide(point(5,60)) && !w.roll->hitSlide(point(5,67)));
    tap(w.roll,point(5,60),Qt::RightButton);CHECK(w.song==song);
    w.undo();w.undo();CHECK(w.song==expression);
#endif
    // A musical phrase, not a painted mockup. Each additional flag below is
    // another gesture through the real piano-roll tool.
    w.edit([&]{
        auto put=[&](int at,int len,int pitch,int vel){
            w.clip().notes.push_back({w.song.nextId++,at*Step,len*Step,pitch,vel});};
        put(16,3,69,82);put(19,1,67,61);put(20,8,64,98);put(28,4,62,81);
        put(16,12,53,74);put(28,4,55,61);put(32,16,57,79);put(32,4,64,89);
        put(36,4,65,91);put(40,8,64,107);put(48,3,62,82);put(51,1,60,78);
        put(48,8,55,76);put(52,12,60,95);put(56,8,52,84);
    });
    for(auto line:{std::array{22,64,23,26,69},std::array{41,64,42,45,72},std::array{54,60,56,61,64}}){
        key(*w.roll,Qt::Key_V);tap(w.roll,point(line[0],line[1]));
        key(*w.roll,Qt::Key_S);drag(w.roll,point(line[2],line[4]),point(line[3],line[4]),Qt::AltModifier);
        CHECK(w.roll->hitSlide(point(line[2],line[4])));
    }
    tap(w.roll,point(7,67));CHECK(w.roll->activeSlide==0);
    CHECK(w.grab().save(dir+"/slide-rectangles.png"));
    std::puts("Slide rectangles: draw/move/resize/delete, expression, undo/redo, save/reopen, real voice isolation OK");
    return 0;
}
#endif
}
