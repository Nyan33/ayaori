// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "../portable/drive_save.hpp"
#include "browser.hpp"
#include "kinu_region.hpp"
#include "library.hpp"
#include "smoke_input.hpp"
#include "src/devices/codec.hpp"
#include "src/devices/player.hpp"
#include <QAction>
#include <QMenu>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QListView>
#include <QListWidget>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTabBar>
#include <QTemporaryDir>
#include <QThreadPool>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
void pumpK(){
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();QApplication::processEvents();
}
template<class F> bool waitK(F ready){
    QElapsedTimer clock;clock.start();
    while(!ready()&&clock.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
    return ready();
}
bool deliver(QWidget* target,const QMimeData& data){
    auto center=target->rect().center();
    QDragEnterEvent enter(center,Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(target,&enter);
    if(!enter.isAccepted())return false;
    QDropEvent drop(center,Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(target,&drop);pumpK();
    return drop.isAccepted()&&drop.dropAction()==Qt::CopyAction;
}
std::vector<float> excerpt(const Song& song,int frames=Rate){
    devices::Stream stream(song);std::vector<float> out(2*frames);
    for(int p=0;p<frames;p+=191)stream.render(p,std::min(191,frames-p),out.data()+p*2);
    return out;
}
// A companion arrangement that keeps the imported patch intact on Lead.
Song hybridStudy(const Song& source){
    auto song=demo();
    song.rack.instruments[2]=source.rack.instruments[2];
    auto& bass=song.rack.instruments[1];bass.enabled=true; bass.levelDb10=-15;
    bass.kinu=devices::KinuPresets[1].patch;
    song.tracks[0].gain=56;song.tracks[1].gain=78;song.tracks[2].gain=98;
    auto& line=song.tracks[2].clips[1].notes;
    for(size_t i=0;i<line.size();++i)line[i].pan=i%2?15:-15;
    line[3].slides.push_back({2*Step,2*Step,72,5,21,81});
    line[13].slides.push_back({2*Step,Step,63,-7,-24,87});
    line[14].pitch=60;
    line[17].pitch=65;
    line[18].pitch=68;
    line[18].length=2*Step;
    line.back().tick-=2*Step;line.back().length=4*Step;
    song.automation.push_back({song.nextId++,{Param::Macro1,3},
        {{0,0,false},{8*PPQ,30,false},{ClipTicks,8,false},{22*PPQ,72,false},{SongTicks,0,false}}});
    song.automation.push_back({song.nextId++,{Param::Macro2,3},
        {{0,10,false},{ClipTicks,82,false},{21*PPQ,6,false},{SongTicks,80,false}}});
    song.automation.push_back({song.nextId++,{Param::Cutoff,2},
        {{0,300,false},{9*PPQ,1120,false},{ClipTicks,460,false},{26*PPQ,1640,false},{SongTicks,270,false}}});
    song.rack.bus[1].append(devices::Compressor{true,-175,28,60,117,60,5});
    song.rack.bus[devices::Master].append(devices::Limiter{true,30,-25,120});
    return song;
}
void makeAudio(const QString& path,int key,int rate){
    Song f;auto& lead=f.rack.instruments[2];lead.enabled=true;lead.kinu=devices::KinuPresets[2].patch;
    lead.levelDb10=40;lead.kinu->sustain=42;
    lead.kinu->attack=13;lead.kinu->decay=680;lead.kinu->release=730;
    // Record a healthy transient without clipping, just as a close mic would.
    f.rack.bus[devices::Master].append(devices::Utility{true,false,80,0,100});
    f.tracks[2].clips[0].notes.push_back({f.nextId++,0,PPQ,key,112});
    auto plan=compile(f,rate);plan.frames=rate*6/5;
    writeWav(plan,pathOf(path));
}
}

int kinuSmoke(const QString& dir) try{
    auto mark=[](const char* title){std::puts(title);std::fflush(stdout);};
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    QTemporaryDir tmp(QDir(dir).absoluteFilePath("temporary-XXXXXX"));CHECK(tmp.isValid());
    const QString a=tmp.filePath("Reed_C4.wav"),b=tmp.filePath("Forêt_D#4.wav"),bad=tmp.filePath("Silent.wav");
    makeAudio(a,60,44100);makeAudio(b,63,32000);
    QFile corrupt(bad);CHECK(corrupt.open(QIODevice::WriteOnly)&&corrupt.write("not wave")==8);corrupt.close();
    Song study;
    auto& notes=study.tracks[2].clips[0].notes;
    notes.push_back({study.nextId++,0,3*PPQ,60,116,{{Step,Step*2,67,-13,-10,94}}});
    notes.push_back({study.nextId++,PPQ*3,PPQ,63,83});
    notes.push_back({study.nextId++,PPQ*4,2*PPQ,67,109});
    notes.push_back({study.nextId++,PPQ*6,2*PPQ,65,112});
    CHECK(study.valid());
    QScrollArea viewport;
    Window w(true,tmp.filePath("preferences.json"),tmp.path());w.load(study);w.select(2,0);
    w.resize(1440,900);w.show();w.activateWindow();pumpK();
    if(w.size()!=QSize(1440,900)||qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(1440,900);w.show();viewport.show();viewport.activateWindow();w.setFocus();pumpK();
    }
    auto prefs=w.prefs;CHECK(prefs.folders.add(Source::Samples,tmp.path())==FolderResult::Added);w.applyPreferences(prefs);
    CHECK(waitK([&]{return !w.library->scanning();}));
    auto* browser=w.browser;
    auto* tabs=browser->findChild<QTabBar*>("browserPages");
    auto* results=browser->findChild<QListView*>("catalogResults");
    auto* query=browser->findChild<QLineEdit*>("catalogSearch");
    CHECK(tabs&&results&&query&&tabs->isVisible());
    tap(tabs,tabs->tabRect(1).center());query->setText("Kinu");
    auto* swap=browser->findChild<QPushButton*>("catalogReplace");
    CHECK(swap && swap->isVisible() && swap->accessibleName()=="Replace · Lead");
    swap->click();pumpK();
    auto& inst=w.song.rack.instruments[2];
    CHECK(inst.enabled&&inst.kinu);
    auto* editor=w.findChild<QDialog*>("kinuEditor");CHECK(editor&&editor->isVisible());
    editor->resize(1080,728);editor->activateWindow();pumpK();
    auto widget=[&](QString id){return editor->findChild<QWidget*>("kinu"+id);};
    auto click=[&](QString id){
        auto* button=editor->findChild<QAbstractButton*>("kinu"+id);
        if(!button||!button->isVisible()||!button->isEnabled())return false;
        button->click();pumpK();return true;
    };
    auto* panelA=widget("APanel"),*panelB=widget("BPanel");
    auto* mode=editor->findChild<QComboBox*>("kinuAMode");
    auto* root=editor->findChild<QComboBox*>("kinuARoot");
    auto* fade=editor->findChild<QSpinBox*>("kinuAFade");
    CHECK(panelA&&panelB&&mode&&root&&fade);
    mark("Kinu / drag filesystem WAV, reject bad audio, switch modes");
    const auto init=w.song;auto dry=excerpt(init);
    auto urls=[](QMimeData& mime,const QString& path){mime.setUrls({QUrl::fromLocalFile(path)});};
    QMimeData unsupported;urls(unsupported,tmp.filePath("Effect.vst3"));CHECK(!deliver(panelA,unsupported));
    QMimeData remote;remote.setUrls({QUrl("https://example.invalid/unread.wav")});CHECK(!deliver(panelA,remote));
    QMimeData mime;urls(mime,a);CHECK(deliver(panelA,mime));
    CHECK(waitK([&]{return inst.kinu->osc[0].sample;}));
    CHECK(root->currentIndex()==60&&inst.kinu->osc[0].audio->rate==44100);
    CHECK(!widget("MorphA")->isEnabled()&&widget("MorphB")->isEnabled());
    auto* choice=editor->findChild<QComboBox*>("kinuTarget");CHECK(choice);
    auto enabled=[&](int row){return choice->model()->index(row,0).flags().testFlag(Qt::ItemIsEnabled);};
    CHECK(choice->currentText()=="Blend"&&!enabled(0)&&enabled(1));
    auto withA=excerpt(w.song);CHECK(withA!=dry);
    QMimeData malformed;urls(malformed,bad);
    CHECK(deliver(panelA,malformed));QThreadPool::globalInstance()->waitForDone(5000);pumpK();
    CHECK(excerpt(w.song)==withA);
    mode->setCurrentIndex(0);CHECK(enabled(0));CHECK(inst.kinu->osc[0].audio&&!inst.kinu->osc[0].sample&&excerpt(w.song)==dry);
    mode->setCurrentIndex(1);CHECK(excerpt(w.song)==withA);
    mark("Kinu / drag decoded browser WAV, reject stale selection");
    tap(tabs,tabs->tabRect(0).center());
    auto second=[&]()->QModelIndex{
        auto rootIdx=browser->view->rootIndex();
        for(int i=0;i<browser->filtered->rowCount(rootIdx);++i){
            auto idx=browser->filtered->index(i,0,rootIdx);
            if(idx.data().toString()==QFileInfo(b).fileName())return idx;
        }
        return {};
    };
    CHECK(waitK([&]{return second().isValid();}));browser->view->setCurrentIndex(second());
    CHECK(waitK([&]{return bool(browser->sample);}));
    QMimeData selected,stale;
    selected.setData("application/x-ayaori-sample",QByteArray::number(browser->sequence));
    stale.setData("application/x-ayaori-sample",QByteArray::number(browser->sequence-1));
    CHECK(!deliver(panelB,stale)&&deliver(panelB,selected));
    CHECK(inst.kinu->osc[1].audio==browser->sample&&inst.kinu->osc[1].root==63);
    CHECK(excerpt(w.song)!=withA);
    auto both=w.song;
    w.undo();CHECK(!inst.kinu->osc[1].audio&&excerpt(w.song)==withA);
    w.undo(true);CHECK(w.song==both);
    tap(tabs,tabs->tabRect(1).center());query->setText("Forêt");
    CHECK(results->model()->rowCount()==1);
    auto row=results->model()->index(0,0);
    CHECK(row.flags().testFlag(Qt::ItemIsDragEnabled));
    std::unique_ptr<QMimeData> fromCatalog(results->model()->mimeData({row}));
    CHECK(fromCatalog&&fromCatalog->urls().size()==1&&fromCatalog->urls().front().toLocalFile()==b);
    CHECK(click("BClear")&&deliver(panelB,*fromCatalog));
    CHECK(waitK([&]{return inst.kinu->osc[1].sample;})&&w.song==both);
    CHECK(editor->grab().save(dir+"/Kinu-dual.png"));
    mark("Kinu / root, pitch tracking, slide and region edits");
    root->setCurrentIndex(72);CHECK(inst.kinu->osc[0].root==72&&excerpt(w.song)!=excerpt(both));
    CHECK(click("ATracking")&&!root->isEnabled());
    auto fixed=excerpt(w.song);CHECK(fixed!=excerpt(both));
    CHECK(click("ATracking")&&root->isEnabled());root->setCurrentIndex(60);
    CHECK(w.song==both);
    auto unslid=both;unslid.tracks[2].clips[0].notes.front().slides.clear();
    auto bent=excerpt(w.song),plain=excerpt(unslid);
    CHECK(std::equal(bent.begin(),bent.begin()+Rate/6,plain.begin())&&bent!=plain);
    auto* start=widget("StartA");CHECK(start&&start->isVisible()&&!widget("MorphA")->isVisible());
    auto c=start->rect().center();drag(start,c,c-QPoint(0,30));
    CHECK(inst.kinu->osc[0].first>0&&excerpt(w.song)!=bent);w.undo();CHECK(w.song==both);
    auto* wave=widget("AWave");CHECK(wave&&wave->isVisible());
    int width=wave->width(),height=wave->height();
    drag(wave,{12,12},{width/12,13});
    drag(wave,{width-12,12},{width*4/5,13});
    auto trim=inst.kinu->osc[0];
    CHECK(trim.first>0&&trim.last<trim.audio->frames()&&excerpt(w.song)!=bent);
    w.undo();CHECK(inst.kinu->osc[0].last==trim.audio->frames()&&inst.kinu->osc[0].first==trim.first);
    w.undo(true);CHECK(inst.kinu->osc[0]==trim);
    CHECK(click("ALoop")&&inst.kinu->osc[0].loop&&fade->isVisible());
    fade->setValue(12);
    drag(wave,{width/12,height-9},{width/4,height-10});
    drag(wave,{width*4/5,height-9},{width*5/8,height-10});
    auto loop=inst.kinu->osc[0];
    CHECK(loop.loopIn>trim.first&&loop.loopOut<trim.last&&loop.fadeMs==12);
    CHECK(editor->grab().save(dir+"/Kinu-loop.png"));
    mark("Kinu / animated depth, oscillator start, bypass and multiple routes");
    auto* pages=editor->findChild<QTabBar*>("kinuTabs");CHECK(pages&&pages->isVisible());
    tap(pages,pages->tabRect(1).center());
    using R=devices::KinuRoute;
    auto route=[&](int i,int from,int to,int amount){
        auto id="kinuRoute"+QString::number(i+1);
        auto* src=editor->findChild<QComboBox*>(id+"Source");
        auto* dst=editor->findChild<QComboBox*>(id+"Target");
        auto* depth=editor->findChild<QSpinBox*>(id+"Number");
        if(!src||!dst||!depth||!src->isVisible())return false;
        src->setCurrentIndex(from);dst->setCurrentIndex(to);depth->setValue(amount);
        return (inst.kinu->routes[i]==R{from,to,amount,true});
    };
    CHECK(route(0,R::Macro1,R::StartA,60));
    auto* macro=widget("Macro1");CHECK(macro&&macro->isVisible()&&macro->isEnabled());
    auto initial=excerpt(w.song);auto center=macro->rect().center();
    drag(macro,center,center-QPoint(0,63));CHECK(inst.kinu->macro[0]>0);
    auto modulated=excerpt(w.song);CHECK(modulated!=initial);
    CHECK(click("Route1Power")&&excerpt(w.song)==initial);
    w.undo();CHECK(excerpt(w.song)==modulated);
    CHECK(route(1,R::Lfo,R::Cutoff,76)&&route(2,R::Macro1,R::PanB,-52));
    CHECK(route(3,R::Envelope,R::GainA,-44)&&route(4,R::Velocity,R::GainB,-36));
    CHECK(route(5,R::Macro2,R::Blend,-32));
    CHECK(excerpt(w.song)!=modulated);pumpK();
    CHECK(editor->grab().save(dir+"/Kinu-matrix.png"));
    tap(pages,pages->tabRect(0).center());CHECK(widget("AWave")->isVisible());
    mark("Kinu / inline automation controls the macro at playback and bypasses manual editing");
    auto* target=editor->findChild<QComboBox*>("kinuTarget");CHECK(target);
    auto manual=w.song;
    target->setCurrentIndex(4);CHECK(target->currentText()=="Macro 1");
    CHECK(click("Automate"));
    auto* automation=w.song.find({Param::Macro1,3});
    CHECK(w.mode==View::Arrange && automation);
    QTimer::singleShot(0,editor,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto* value=dialog->findChild<QSpinBox*>("value");
        auto* bar=dialog->findChild<QSpinBox*>("bar");
        auto* add=dialog->findChild<QPushButton*>("add");
        auto* buttons=dialog->findChild<QDialogButtonBox*>();
        if(!value||!bar||!add||!buttons){dialog->reject();return;}
        bar->setValue(2);value->setValue(89);add->click();
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    sendMouse(w.arrange,w.arrange->automationRect(automation->id).center(),QEvent::MouseButtonDblClick);
    CHECK(w.song.value({Param::Macro1,3},4*PPQ)==89);
    CHECK(excerpt(w.song,Rate*3)!=excerpt(manual,Rate*3));
    CHECK(w.grab().save(dir+"/Kinu-macro-lane.png"));
    w.editKinu(2);pumpK();CHECK(editor->isVisible()&&!macro->isEnabled());
    CHECK(click("RemoveLane")&&macro->isEnabled()&&!w.song.find({Param::Macro1,3}));
    CHECK(excerpt(w.song,Rate*3)==excerpt(manual,Rate*3));w.undo();
    CHECK(!macro->isEnabled()&&w.song.value({Param::Macro1,3},4*PPQ)==89);
    mark("Kinu / six serial inserts, bypass, independent mix, reorder and measured response");
    tap(pages,pages->tabRect(2).center());
    auto* effect=editor->findChild<QComboBox*>("kinuEffect");
    auto* order=editor->findChild<QListWidget*>("kinuOrder");
    auto* probe=widget("Probe");
    CHECK(effect&&order&&probe&&effect->isVisible());
    auto unaffected=w.song.rack.bus;
    for(int i=1;i<=6;++i){
        effect->setCurrentIndex(i-1);CHECK(click("AddFx"));
        CHECK(inst.kinu->fx.count==i&&order->count()==i&&order->currentRow()==i-1);
        CHECK(inst.kinu->fx.slotsByOrder[i-1].type==i);
    }
    const auto wet=w.song;
    CHECK(click("AddFx")&&inst.kinu->fx.count==7);
    CHECK(click("RemoveFx")&&inst.kinu->fx.count==6);
    order->setCurrentRow(3);pumpK();
    CHECK(click("Earlier")&&inst.kinu->fx.slotsByOrder[2].id==4);
    CHECK(excerpt(w.song)!=excerpt(wet));
    CHECK(click("Later")&&inst.kinu->fx.slotsByOrder[3].id==4);
    CHECK(excerpt(w.song)==excerpt(wet));
    CHECK(order->model()->moveRows({},3,1,{},2));pumpK();CHECK(inst.kinu->fx.slotsByOrder[2].id==4);
    w.undo();CHECK(inst.kinu->fx.slotsByOrder[3].id==4&&excerpt(w.song)==excerpt(wet));
    order->setCurrentRow(3);pumpK();
    CHECK(click("FxPower")&&!inst.kinu->fx.slotsByOrder[3].enabled&&excerpt(w.song)!=excerpt(wet));
    CHECK(!widget("Fx4Mix")->isEnabled());
    CHECK(click("FxPower")&&inst.kinu->fx.slotsByOrder[3].enabled);
    auto exact=[&](QString id,double value){
        auto* dial=widget(id);if(!dial||!dial->isVisible())return false;
        tap(dial,dial->rect().center(),Qt::RightButton);
        auto* box=dial->findChild<QDoubleSpinBox*>("typeValue");
        if(!box||!box->isVisible())return false;
        box->setValue(value);key(*box,Qt::Key_Return);pumpK();return true;
    };
    CHECK(exact("Fx4Mix",30)&&inst.kinu->fx.slotsByOrder[3].mix==30);
    CHECK(exact("Fx4P1",245)&&inst.kinu->fx.slotsByOrder[3].params[0]==245);
    CHECK(exact("Fx4P2",48)&&inst.kinu->fx.slotsByOrder[3].params[1]==48);
    CHECK(inst.kinu->fx.slotsByOrder[4]==wet.rack.instruments[2].kinu->fx.slotsByOrder[4]);
    CHECK(w.song.rack.bus==unaffected);
    CHECK(waitK([&]{return probe->property("ready").toBool();}));
    CHECK(editor->grab().save(dir+"/Kinu-FX.png"));
    tap(pages,pages->tabRect(0).center());pumpK();
    CHECK(exact("Level",4.5)&&inst.levelDb10==45);
    CHECK(editor->grab().save(dir+"/Kinu-sound.png"));
    mark("Kinu / save project and portable patch");
    const auto builtIn=QString("/Ayaori.data/Plugins/org.ayaori.kinu/Presets");
    const auto patchPath=tmp.path()+builtIn+"/Nacre.kinu";
    CHECK(!QFileInfo::exists(patchPath));
    auto patchAction=[&](bool save){
        QTimer guard;guard.setSingleShot(true);
        QObject::connect(&guard,&QTimer::timeout,editor,[]{
            if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();
        });
        QObject local;bool ok=false;
        QTimer::singleShot(0,&local,[&]{
            if(save){
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                ok=ayaori::portable::test::save(d,QCoreApplication::applicationDirPath()+builtIn,"Nacre",tmp.path(),
                                               dir+"/Kinu-save.png");
                if(!ok&&d)d->reject();
                return;
            }
            auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!dialog||dialog->objectName()!="kinuFile")return;
            dialog->selectFile(patchPath);
            ok=QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection);
        });
        guard.start(10000);bool clicked=click(save?"Save":"Open");guard.stop();
        return clicked&&ok;
    };
    CHECK(patchAction(true)&&QFileInfo(patchPath).size()>10000);
    CHECK(!QFileInfo::exists(tmp.filePath("Nacre.kinu")));
    mark("Kinu / Save New proposed application sibling; explicit portable data folder selected");
    CHECK(w.saveAs(tmp.filePath("Kinu-samples.ayaori")));
    auto path=w.file;auto archived=w.song;
    QFile project(path);CHECK(project.open(QIODevice::ReadOnly));
    QFile proof(dir+"/Kinu-samples.ayaori");CHECK(proof.open(QIODevice::WriteOnly)&&proof.write(project.readAll())==project.size());
    proof.close();project.close();
    CHECK(QFile::remove(a)&&QFile::remove(b)&&!QFile::exists(a)&&!QFile::exists(b));
    CHECK(click("Next")&&w.song!=archived&&patchAction(false));
    CHECK(w.song==archived&&excerpt(w.song)==excerpt(archived));
    QFile from(patchPath);CHECK(from.open(QIODevice::ReadOnly));
    QFile saved(dir+"/Nacre.kinu");CHECK(saved.open(QIODevice::WriteOnly)&&saved.write(from.readAll())==from.size());saved.close();
    w.load(Song{});w.openFile(path);CHECK(w.song==archived&&excerpt(w.song)==excerpt(archived));
    mark("Kinu / project and patch reopened without either original WAV");
    Song other;other.rack.bus[1].append(devices::Fx::Delay);
    w.load(other);CHECK(w.library->entry(0)&&w.library->entry(0)->device==Device::Kinu);
    w.install(*w.library->entry(0),1);pumpK();editor=w.findChild<QDialog*>("kinuEditor");
    CHECK(editor&&editor->isVisible()&&patchAction(false));
    CHECK(w.song.rack.instruments[1]==archived.rack.instruments[2]&&w.song.rack.bus==other.rack.bus);
    mark("Kinu / patch loaded onto Bass with its own inserts and preserved the destination mixer");
    mark("Kinu / play from a portable project and compare every sample with File > Export");
    w.window()->activateWindow();w.setFocus();pumpK();
    const auto song=hybridStudy(archived);CHECK(song.valid());
    w.load(song);CHECK(w.saveAs(dir+"/Kinu-Hybrid.ayaori"));
    auto example=w.file;w.load(Song{});w.openFile(example);CHECK(w.song==song);
    auto normal=excerpt(song,Rate*3);
    auto difference=[&](const Song& control){
        auto alternate=excerpt(control,Rate*3);
        double energy=0;
        for(size_t i=0;i<normal.size();++i){
            const auto v=double(normal[i])-alternate[i];energy+=v*v;
        }
        return std::sqrt(energy/normal.size());
    };
    auto muted=song;muted.tracks[2].gain=0;
    auto noFx=song;noFx.rack.instruments[2].kinu->fx={};
    auto manualSound=song;manualSound.automation.erase(manualSound.automation.begin(),manualSound.automation.begin()+2);
    double leadRms=difference(muted),fxRms=difference(noFx),macroRms=difference(manualSound);
    std::printf("Kinu / stereo mix RMS difference: lead %.5f, FX %.5f, macros %.5f\n",leadRms,fxRms,macroRms);
    CHECK(leadRms>.020&&fxRms>.001&&macroRms>.001);
    float audio[4096]{};
    w.sound.stop();w.sound.collect();w.sound.pull(audio,512);w.sound.collect();
    w.seek(0);
    if(w.sound.looping())w.loop->click();
    CHECK(w.play->isVisible());tap(w.play,w.play->rect().center());
    CHECK(w.sound.playing()&&!w.sound.looping());
    const int frames=compile(w.song).frames;
    QByteArray received;
    while(received.size()<frames*4){
        auto part=w.sound.read(std::min<qsizetype>(2173,frames*4-received.size()));
        CHECK(!part.isEmpty());received+=part;
        if(received.size()%5==0)w.refresh();
    }
    CHECK(!w.sound.playing()&&w.sound.position()==frames);w.stop();
    auto* exporter=w.findChild<QAction*>("fileExport");
    CHECK(exporter&&w.fileMenu->actions().contains(exporter));
    QTimer watchdog;watchdog.setSingleShot(true);
    QObject::connect(&watchdog,&QTimer::timeout,&w,[&]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();
    });
    const auto exportPath=tmp.filePath("Kinu.wav");
    QTimer::singleShot(0,&w,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        d->findChild<QComboBox*>("format")->setCurrentIndex(0);
        d->findChild<QLineEdit*>("destination")->setText(exportPath);
        d->findChild<QPushButton*>("render")->click();
    });
    watchdog.start(20000);exporter->trigger();watchdog.stop();
    CHECK(w.status->text().startsWith("Exported ")&&w.song==song);
    QFile file(exportPath);CHECK(file.open(QIODevice::ReadOnly));
    const auto bounce=file.readAll();
    CHECK(bounce.size()==44+4*frames&&bounce.mid(44)==received);
    int peak=0;auto read=readWav(pathOf(exportPath));
    for(auto pcm:read->pcm)peak=std::max(peak,std::abs(int(pcm)));
    CHECK(peak>2000&&peak<32767&&read->rate==48000);
    QFile out(dir+"/Kinu-Hybrid.wav");CHECK(out.open(QIODevice::WriteOnly)&&out.write(bounce)==bounce.size());
    std::printf("Kinu hybrid: two samples, six insert FX, two animated macros and a separate bus compressor. Play = File Export: %d PCM samples; peak %d/32767.\n",2*frames,peak);
    auto touch=w.prefs;touch.touch=true;w.applyPreferences(touch);w.editKinu(2);pumpK();
    editor=w.findChild<QDialog*>("kinuEditor");CHECK(editor&&editor->isVisible());
    editor->resize(980,670);pumpK();
    CHECK(widget("AWave")&&widget("AWave")->isVisible()&&widget("AWave")->width()>110);
    CHECK(editor->grab().save(dir+"/Kinu-touch.png"));
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"Kinu test: %s\n",e.what());return 1;}
} // namespace ui
