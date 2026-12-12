// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "browser.hpp"
#include <QElapsedTimer>
#include <cmath>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QDialog>
#include <QPainter>
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QPushButton>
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
static void drag(QWidget* target,QPoint start,QPoint end,Qt::KeyboardModifiers m=Qt::NoModifier){
    auto event=[&](QPoint p,QEvent::Type type,Qt::MouseButton b,Qt::MouseButtons held){
        QMouseEvent e(type,p,target->mapToGlobal(p),b,held,m);
        QApplication::sendEvent(target,&e);
    };
    event(start,QEvent::MouseButtonPress,Qt::LeftButton,Qt::LeftButton);
    event((start+end)/2,QEvent::MouseMove,Qt::NoButton,Qt::LeftButton);
    event(end,QEvent::MouseMove,Qt::NoButton,Qt::LeftButton);
    event(end,QEvent::MouseButtonRelease,Qt::LeftButton,Qt::NoButton);
    QApplication::processEvents();
}
static void key(QWidget& w,int k,Qt::KeyboardModifiers m=Qt::NoModifier) {
    QKeyEvent press(QEvent::KeyPress,k,m),release(QEvent::KeyRelease,k,m);
    QApplication::sendEvent(&w,&press);QApplication::sendEvent(&w,&release);QApplication::processEvents();
}
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"desktop workflow:%d: %s\n",__LINE__,#x);return 1;}}while(false)
int smoke(const QString& dir) {
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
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
    Window w(true,prefsPath,library);
    w.resize(1440,900);w.show();w.activateWindow();QApplication::processEvents();
    auto capture=[&](QString view){QApplication::processEvents();return w.grab().save(dir+"/"+view+".png");};
    CHECK(w.mode==View::Arrange && w.arrange->isVisible() && !w.mixer->isVisible());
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
    key(w,Qt::Key_F8);CHECK(w.mode==View::Automation&&w.lanes->isVisible());
    key(w,Qt::Key_F9);CHECK(w.mode==View::Mixer&&w.mixer->isVisible()&& !w.roll->isVisible());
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
    CHECK(w.song==changed);
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano);
    auto note=w.clip().notes.back();
    auto r=w.roll->noteRect(note);auto dx=w.roll->gridRect().width()/64;
    auto press=r.center();
    drag(w.roll,press,press+QPoint(dx*2,0));CHECK(w.clip().notes.back().tick==note.tick+2*Step);
    CHECK(!w.roll->cursor().pixmap().isNull());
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
    QPixmap sheet(960,136);sheet.fill(deck);
    {
        QPainter p(&sheet);
        QStringList names={"Pick","Draw","Erase","Move","Resize","Velocity","Audition","Seek","Curve"};
        for(int i=0;i<int(Pointer::Count);++i){
            auto art=pointerArt(Pointer(i),2.);CHECK(art.size()==QSize(64,64));
            art.setDevicePixelRatio(1);
            p.drawPixmap(20+106*i,15,art);
            text(p,QRect(106*i,90,106,27),names[i],dim,13,true,Qt::AlignCenter);
        }
    }
    CHECK(sheet.save(dir+"/cursors.png"));
    key(w,Qt::Key_F7);
    tap(w.arrange,w.arrange->cell(2,0).center());
    auto sourceRect=w.roll->gridRect();
    tap(w.roll,QPoint(sourceRect.left()+sourceRect.width()/2,9),Qt::RightButton);
    CHECK(w.song.tracks[2].placements[0].source==8*PPQ);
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
    w.load(changed);key(w,Qt::Key_F8);
    auto editCurve=[&](int lane,int middle,bool accept){
        QTimer::singleShot(0,&w,[&,middle,accept]{
            auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            d->findChild<QSpinBox*>("bar")->setValue(5);
            d->findChild<QSpinBox*>("value")->setValue(middle);
            d->findChild<QPushButton*>("add")->click();
            d->findChild<QDialogButtonBox*>()->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
        });
        QPoint p(410,32+(w.lanes->height()-32)*(2*lane+1)/14);
        sendMouse(w.lanes,p,QEvent::MouseButtonDblClick);
        w.activateWindow();w.setFocus();QApplication::processEvents();
    };
    editCurve(0,143,false);CHECK(w.song==changed);
    editCurve(0,143,true);CHECK(w.song.value(Tempo,ClipTicks)==143);
    editCurve(1,38,true);editCurve(3,60,true);editCurve(5,93,true);
    auto curveBefore=w.song;
    auto p0=w.lanes->keyPoint(0,w.song.find(Tempo)->keys[1]).toPoint();
    auto p1=w.lanes->keyPoint(0,{12*PPQ,167,false}).toPoint();
    drag(w.lanes,p0,p1);
    CHECK(w.song.find(Tempo)->keys[1].tick==12*PPQ && std::abs(w.song.find(Tempo)->keys[1].value-167)<2);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==curveBefore);
    w.seek(7*PPQ);CHECK(capture("automation"));w.load(changed);w.changeView(View::Arrange);
    bool settingsShot=false;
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
            d->findChild<QDialogButtonBox*>()->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
        });
        key(w,Qt::Key_Comma,Qt::ControlModifier);
        w.activateWindow();w.setFocus();QApplication::processEvents();
    };
    configure(false);CHECK(settingsShot&&w.prefs==Preferences{}&&!QFile::exists(prefsPath));
    configure(true);CHECK(w.sound.requestedBuffer()==512 && !w.prefs.audition && !w.roll->ghost);
    CHECK(w.roll->step==2 && w.roll->velocity==84 && w.song==changed);
    key(w,Qt::Key_N,Qt::ControlModifier);CHECK(w.song.bpm==143);
    {
        Window restarted(true,prefsPath,library);
        CHECK(restarted.browser->stars.contains(library));
        CHECK(restarted.prefs==w.prefs && restarted.roll->step==2 && !restarted.roll->ghost);
        CHECK(restarted.sound.requestedBuffer()==512 && restarted.song.bpm==120);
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
    w.select(0,0);CHECK(!w.slide->isVisible());
    w.select(2,0);CHECK(w.slide->isVisible());
    tap(w.roll,w.roll->noteRect(notes[0]).center());
    key(*w.roll,Qt::Key_S);CHECK(w.roll->tool==Roll::Glide);
    auto point=[&](int step,int pitch){return w.roll->noteRect({0,step*Step,Step,pitch,0}).center();};
    drag(w.roll,point(4,64),point(11,67));
    const auto& edited=w.song.tracks[2].clips[0].notes;
    CHECK(edited[0].slides.size()==1 && edited[1].slides.empty() && edited[0].slides.front().pitch==67);
    CHECK(edited[0].slides.front().offset==PPQ && edited[0].slides.front().length==2*PPQ);
    auto plan=compile(w.song);
    CHECK(plan.events.size()==4 && plan.tones[0].glide && !plan.tones[1].glide);
    std::array<float,2048> a{},b{};
    render(compile(song),2*Rate-2048,1024,a.data());render(plan,2*Rate-2048,1024,b.data());
    CHECK(a!=b);
    CHECK(w.grab().save(dir+"/slides.png"));
    auto saved=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==song);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==saved);
    CHECK(w.saveAs(tmp.filePath("slides.ayaori")));
    w.load(Song{});w.openFile(tmp.filePath("slides.ayaori"));CHECK(w.song==saved);
    CHECK(w.song.tracks[2].clips[0].notes[1].slides.empty());
    std::puts("S gesture: real engine, two held voices, one glide, no retrigger, undo/redo and reopen OK");
    return 0;
}
#endif
}
