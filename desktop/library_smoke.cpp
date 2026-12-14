// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "legacy_fixture.hpp"
#include "tests/catalog_probe.hpp"
#include "src/devices/factory_bank.hpp"
#include "browser.hpp"
#include "library.hpp"
#include "automation_smoke.hpp"
#include <QDialog>
#include <QInputMethodEvent>
#include <QCheckBox>
#include <QScrollArea>
#include <exception>
#include <QThreadPool>
#include <QAction>
#include <QMenu>
#include <QDoubleSpinBox>
#include <QDialogButtonBox>
#include <algorithm>
#include <QTabBar>
#include <QListView>
#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTemporaryDir>

namespace ui {
namespace {
// A self-contained musical regression fixture; no installed banks or samples.
Song copperStudy(){
    auto s=demo();
    auto& bass=s.rack.instruments[1];
    auto& lead=s.rack.instruments[2];
    bass.enabled=lead.enabled=true; bass.levelDb10=0;lead.levelDb10=-15;
    bass.kinu=devices::KinuPresets[1].patch;
    lead.kinu=devices::KinuPresets[2].patch;
    s.tracks[0].gain=63;s.tracks[1].gain=95;s.tracks[2].gain=86;
    auto& line=s.tracks[2].clips[1].notes;
    for(size_t i=0;i<line.size();++i)line[i].pan=i%2?14:-14;
    line[3].slides.push_back({2*Step,2*Step,72,5,21,81});
    line[13].slides.push_back({2*Step,Step,63,-7,-24,87});
    line.back().length=2*Step;
    s.automation.push_back({s.nextId++,{Param::Cutoff,2},
        {{0,180,false},{8*PPQ,580,false},{ClipTicks,320,false},{22*PPQ,1440,false},{SongTicks,215,false}}});
    s.automation.push_back({s.nextId++,{Param::MorphA,3},
        {{0,10,false},{ClipTicks,29,false},{24*PPQ,53,false},{SongTicks,13,false}}});
    s.automation.push_back({s.nextId++,{Param::Blend,3},
        {{0,25,false},{10*PPQ,44,false},{ClipTicks,22,false},{26*PPQ,56,false},{SongTicks,24,false}}});
    s.rack.bus[2].append(devices::Delay{true,true,true,375,720,92,25,32});
    s.rack.bus[2].append(devices::Reverb{true,12,1350,58,18});
    s.rack.bus[devices::Master].append(devices::Limiter{true,25,-25,120});
    return s;
}
}
int librarySmoke(const QString& dir) try {
    auto progress=[](const char* stage){std::puts(stage);std::fflush(stdout);};
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QDir root(tmp.path());CHECK(root.mkpath("Instruments")&&root.mkpath("Drum kits"));
    const QString plugs=tmp.filePath("Instruments"),samples=tmp.filePath("Drum kits");
    QFile external(plugs+"/Orbit.vst3");
    CHECK(external.open(QIODevice::WriteOnly)&&external.write("not a module")==12);external.close();
    // Headless CI can clamp a top-level window to a 1024 px work area.
    // Use the same live, scrollable host as the F9 workflow in that case.
    QScrollArea viewport;
    auto session=std::make_unique<Window>(true,tmp.filePath("preferences.json"),tmp.path());
    auto& w=*session;
    w.load(demo());w.select(2,0);
    w.resize(1440,900);w.show();w.activateWindow();QApplication::processEvents();
    const QSize desktop(1440,900);
    if(w.size()!=desktop||qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);
        viewport.setWidget(&w);w.resize(desktop);w.show();viewport.show();
        viewport.activateWindow();w.setFocus();QApplication::processEvents();
    }
    CHECK(w.size()==desktop);
    progress("Library: preferences and folder normalization");
    const auto initial=w.song;CHECK(w.library->rowCount()==0);
    auto wait=[](auto condition){
        QElapsedTimer timer;timer.start();
        while(!condition()&&timer.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
        return condition();
    };
    progress("Preferences: theme preview, cancellation, audio and restart");
    const auto originalDeck=deck,originalAccent=amber;
    auto themeDialog=[&](bool save){
        bool passed=false;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* tabs=dialog->findChild<QTabWidget*>("preferencesTabs");
            auto* theme=dialog->findChild<QComboBox*>("theme");
            auto* accent=dialog->findChild<QComboBox*>("accent");
            auto* frames=dialog->findChild<QComboBox*>("buffer");
            auto* buttons=dialog->findChild<QDialogButtonBox*>();
            if(!theme||!accent||!tabs||!frames||!buttons){dialog->reject();return;}
            frames->setCurrentIndex(frames->findData(256));
            tabs->setCurrentWidget(theme->parentWidget());
            theme->setCurrentIndex(int(Theme::Midnight));
            accent->setCurrentIndex(int(Accent::Mint));
            passed=deck!=originalDeck && amber!=originalAccent && amber==QApplication::palette().highlight().color()
                && theme->isVisible() && dialog->grab().save(dir+"/theme-settings.png");
            buttons->button(save?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
        });
        w.settings();
        w.window()->activateWindow();w.setFocus();QApplication::processEvents();
        return passed;
    };
    CHECK(themeDialog(false) && deck==originalDeck && amber==originalAccent && !QFileInfo::exists(w.settingsPath));
    CHECK(themeDialog(true) && w.prefs.theme==Theme::Midnight && w.prefs.accent==Accent::Mint);
    CHECK(w.sound.requestedBuffer()==256 && readPreferences(w.settingsPath)==w.prefs && w.song==initial);
    CHECK(w.grab().save(dir+"/theme-midnight.png"));
    applyTheme(Theme::Graphite,Accent::Automatic);
    {
        auto restarted=std::make_unique<Window>(true,w.settingsPath,tmp.path());
        CHECK(restarted->prefs==w.prefs && restarted->sound.requestedBuffer()==256);
        CHECK(deck!=originalDeck && amber==themeAccent(Theme::Midnight,Accent::Mint));
    }
    w.applyPreferences(Preferences{});
    CHECK(writePreferences(w.settingsPath,w.prefs));
    CHECK(amber==originalAccent && deck==originalDeck);
    w.window()->activateWindow();w.setFocus();QApplication::processEvents();
    auto configure=[&](int op){
        bool passed=false;
        QObject guard;
        QTimer::singleShot(0,&guard,[&,op]{
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d)return;
            auto* page=d->findChild<QWidget*>("librarySettings");
            auto* tabs=d->findChild<QTabWidget*>();
            if(!page||!tabs){d->reject();return;}
            tabs->setCurrentWidget(page);
            auto* lines=page->findChild<QListWidget*>("libraryRoots");
            auto* samplePage=d->findChild<QWidget*>("sampleSettings");
            if(!samplePage){d->reject();return;}
            auto* input=page->findChild<QLineEdit*>("rootPath");
            auto click=[&](QString id){d->findChild<QPushButton*>(id)->click();};
            if(op<=1){
                auto* guide=page->findChild<QLabel*>("pluginGuide");
                input->setFocus();workflow::pump();
                input->setText(plugs);key(*input,Qt::Key_Return);
                passed=d->isVisible() && lines->count()==1 && guide && guide->isVisible() && guide->openExternalLinks()
                    && guide->text().contains("https://github.com/Nyan33/ayaori#external-instruments");
                if(op==1)passed=passed&&d->grab().save(dir+"/library-settings.png");
                input->setText(plugs+"/.");click("addRoot");
                passed=passed&&lines->count()==1;
                tabs->setCurrentWidget(samplePage);
                samplePage->findChild<QLineEdit*>("sampleRootPath")->setText(samples);
                click("addSampleRoot");
                passed=passed&&samplePage->findChild<QListWidget*>("sampleRoots")->count()==1;
                if(op==1)passed=passed&&d->grab().save(dir+"/sample-settings.png");
            }else if(op==2){
                click("removeRoot");passed=lines->count()==0;
            }else passed=lines->count()==1;
            if(!op)d->reject();else click("scanRoots");
        });
        key(w,Qt::Key_Comma,Qt::ControlModifier);w.window()->activateWindow();w.setFocus();QApplication::processEvents();
        return passed&&wait([&]{return !w.library->scanning();});
    };
    CHECK(configure(0));CHECK(w.prefs.folders==Folders());CHECK(w.library->revision()==0);
    CHECK(configure(1)&&w.library->revision()==1);
    CHECK(w.library->rowCount()==1&&w.library->entry(0)->name=="Orbit");
    CHECK(w.browser->locations->findData(samples)>=0&&w.prefs==readPreferences(w.settingsPath));
    auto* tabs=w.browser->findChild<QTabBar*>("browserPages");
    CHECK(tabs&&tabs->isVisible());tap(tabs,tabs->tabRect(1).center());
    auto* query=w.browser->findChild<QLineEdit*>("catalogSearch");
    auto* kind=w.browser->findChild<QComboBox*>("catalogFilter");
    auto* results=w.browser->findChild<QListView*>("catalogResults");
    auto* choose=w.browser->findChild<QPushButton*>("catalogApply");
    CHECK(query&&query->isVisible()&&results&&kind&&choose&&results->model()->rowCount()==0);
    auto* guide=w.browser->findChild<QLabel*>("pluginGuide");
    CHECK(guide && guide->isVisible() && guide->openExternalLinks());
    for(QString value:{"Track source","Piano","Lead","Drums","Bass","Thread Studies","EQ","Delay","Kinu","Neptunia","MIDI Out","guitar"}){
        query->setText(value);CHECK(!results->model()->rowCount() && guide->isVisible() && !choose->isEnabled());
    }
    CHECK(w.grab().save(dir+"/library-side.png"));
    progress("Library: filter, accessibility and keyboard");
    auto scope=[&](QString name){kind->setCurrentIndex(kind->findText(name));};
    query->clear();scope("Unavailable");CHECK(results->model()->rowCount()==1&&!choose->isEnabled());
    CHECK(results->currentIndex().data(Qt::ToolTipRole).toString().contains("incompatible VST3 binary"));
    CHECK(results->currentIndex().data(Qt::AccessibleTextRole).toString().contains("incompatible VST3 binary"));
    CHECK(!w.browser->findChild<QLabel*>("catalogReason")&&results->sizeHintForRow(0)==29);
    key(*query,Qt::Key_Return);CHECK(w.song==initial);
    scope("Instruments");CHECK(results->model()->rowCount()==0);
    scope("Effects");CHECK(results->model()->rowCount()==0);
    // Only user files may populate the Samples tab. They must not leak
    // into the unified Plug-ins sidebar or either fixed-role picker.
    auto source=compile(demo());source.frames=Rate/4;
    for(const auto& name:QStringList{"Lead","Bass","Drums"}){
        source.frames+=100; // distinguish the three files on replacement
        writeWav(source,pathOf(samples+"/"+name+".wav"));
    }
    w.library->scan(w.prefs.folders);
    CHECK(wait([&]{return !w.library->scanning();}) && w.library->rowCount()==4);
    scope("All");query->setText("Lead");CHECK(!results->model()->rowCount());
    tap(tabs,tabs->tabRect(2).center());CHECK(results->model()->rowCount()==3 && guide->isHidden());
    progress("Library: selected destination vs. independent new instrument tracks");
    auto* swap=w.browser->findChild<QPushButton*>("catalogReplace");
    w.load(Song::blank());query->setFocus();
    CHECK(!results->selectionModel()->hasSelection());
    key(*query,Qt::Key_Return);CHECK(!w.song.trackCount() && !w.history.canUndo());
    query->setText("Lead");CHECK(swap&&swap->isHidden()&&choose->isEnabled());
    results->selectionModel()->clearSelection();
    CHECK(results->currentIndex().isValid()&&!choose->isEnabled());
    key(*query,Qt::Key_Return);CHECK(!w.song.trackCount());
    key(*query,Qt::Key_Down);CHECK(results->hasFocus()&&choose->isEnabled());query->setFocus();
    QInputMethodEvent composing("未",{});
    QApplication::sendEvent(query,&composing);key(*query,Qt::Key_Return);
    CHECK(!w.song.trackCount());
    QInputMethodEvent finished;QApplication::sendEvent(query,&finished);
    QKeyEvent repeated(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier,{},true);
    QApplication::sendEvent(query,&repeated);CHECK(!w.song.trackCount());
    query->setCursorPosition(4);
    QKeyEvent space(QEvent::KeyPress,Qt::Key_Space,Qt::NoModifier," ");
    QApplication::sendEvent(query,&space);
    CHECK(query->text()=="Lead "&&!w.sound.playing());
    query->setCursorPosition(4);key(*query,Qt::Key_Delete);
    CHECK(query->text()=="Lead"&&!w.history.canUndo());
    key(*query,Qt::Key_Return);
    CHECK(wait([&]{return w.song.tracks[0].active&&w.song.tracks[0].sample.data&&swap->isVisible();}));
    CHECK(!w.status->text().startsWith("Lead  →"));
    query->setText("Bass");key(*query,Qt::Key_Return);
    CHECK(wait([&]{return w.track==1&&w.song.tracks[1].sample.data&&w.song.tracks[0].sample.data;}));
    query->setText("Drums");
    CHECK(swap->isVisible() && swap->accessibleName()=="Replace · Bass" && choose->accessibleName()=="Add track");
    CHECK(w.grab().save(dir+"/add-or-replace.png"));
    auto twin=std::make_unique<Song>(w.song);swap->click();
    CHECK(wait([&]{return w.song.tracks[1].sample!=twin->tracks[1].sample;}));
    CHECK(w.song.trackCount()==2 && w.trackTitle(1)=="Bass");
    CHECK(w.song.tracks[0]==twin->tracks[0]);w.undo();CHECK(w.song==*twin);
    key(*query,Qt::Key_Return,Qt::ControlModifier);
    CHECK(wait([&]{return w.track==2 && w.song.tracks[2].sample.data && w.song.tracks[1]==twin->tracks[1];}));
    w.undo();CHECK(w.song==*twin);
    w.load(initial);w.select(2,0);query->clear();
    tap(tabs,tabs->tabRect(1).center());scope("Effects");
    CHECK(swap->isHidden() && !results->model()->rowCount());
    query->setText("DeLAy ping");CHECK(!results->model()->rowCount() && !choose->isEnabled());
    key(*query,Qt::Key_Return);CHECK(w.song==initial && !w.history.canUndo());
    query->clear();scope("All");
    for(const auto& name:QStringList{"Lead","Bass","Drums"})CHECK(QFile::remove(samples+"/"+name+".wav"));
    progress("Library: rescan and remove roots");
    CHECK(external.remove()&&configure(3)&&w.library->revision()==3&&w.library->rowCount()==0);
    CHECK(configure(2)&&w.library->revision()==4);
    CHECK(w.prefs.folders.paths(Source::Plugins).isEmpty()&&w.prefs==readPreferences(w.settingsPath));
    CHECK(w.song==initial&&!w.history.canUndo());
    progress("Library: make local WAV and SF2");
    auto kit=Song{};
    kit.tracks[0].clips[0].notes={{kit.nextId++,0,PPQ,36,110}};
    auto hit=compile(kit);hit.frames=Rate/4;
    writeWav(hit,pathOf(samples+"/Hollow.wav"));
    auto bytes=devices::factoryBank();
    QFile sf2(samples+"/Kite.sf2");CHECK(sf2.open(QIODevice::WriteOnly));
    CHECK(sf2.write(reinterpret_cast<const char*>(bytes.data()),qint64(bytes.size()))==qint64(bytes.size()));
    sf2.close();
    auto* refresh=w.browser->findChild<QToolButton*>("refreshCatalog");
    CHECK(refresh);
    progress("Library: discover local WAV and SF2");
    query->setText("Lead");refresh->click();
    CHECK(w.library->scanning()&&!choose->isEnabled());
    QKeyEvent whileScanning(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    QApplication::sendEvent(query,&whileScanning);CHECK(w.song==initial);
    CHECK(wait([&]{return !w.library->scanning();})&&w.library->rowCount()==2);
    query->clear();
    w.browser->browse(samples);
    CHECK(wait([&]{return w.browser->filtered->rowCount(w.browser->view->rootIndex())==1;}));
    w.browser->updateCount();
    CHECK(w.browser->locations->toolTip().contains("WAV: 1"));
    for(auto* child:w.browser->findChildren<QLabel*>())
        CHECK(!child->text().contains("Projects:")&&!child->text().contains("•      Projects"));
    progress("Library: mixer and instrument list");
    key(w,Qt::Key_F9);CHECK(w.mode==View::Mixer);
    auto click=[&](QString id){
        auto* button=w.mixer->findChild<QWidget*>(id);
        if(!button||!button->isVisible()||!button->isEnabled())return false;
        tap(button,button->rect().center());return true;
    };
    CHECK(click("bus1") && w.track==1);
    w.picker(false,1);workflow::pump();
    auto* picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    CHECK(picker && picker->objectName()=="instrumentCatalog");
    auto* input=picker->findChild<QLineEdit*>("catalogSearch");
    auto* list=picker->findChild<QListView*>("catalogResults");
    auto* apply=picker->findChild<QPushButton*>("catalogApply");
    CHECK(input && list && apply && !list->model()->rowCount());
    for(const auto& name:QStringList{"Kite","Piano","Hollow","Kinu","Thread Studies","Track source","Delay"}){
        input->setText(name);CHECK(!list->model()->rowCount() && !apply->isEnabled());
    }
    input->clear();CHECK(picker->grab().save(dir+"/library-instruments.png"));
    picker->reject();workflow::pump();w.window()->activateWindow();w.setFocus();workflow::pump();
    auto pick=[&](QString name){
        if(!w.browser->isVisible())w.toggleBrowser();
        if(tabs->currentIndex()!=2)tap(tabs,tabs->tabRect(2).center());
        query->setText(name);
        if(!swap->isVisible() || !swap->isEnabled() || results->model()->rowCount()!=1)return false;
        swap->click();workflow::pump();
        return true;
    };
    auto& inst=w.song.rack.instruments[1];
    auto& sample=w.song.tracks[1].sample;
    progress("Library: pick local WAV and SF2");
    CHECK(pick("Kite")&&wait([&]{return inst.enabled&&inst.font;}));
    CHECK(inst.font->digest()==devices::SoundFont::parse(bytes)->digest());
    CHECK(pick("Hollow")&&wait([&]{return sample.data&&!inst.enabled;}));
    CHECK(sample.rootKey==41&&sample.data->frames()==Rate/4&&inst.font);
    const auto loaded=w.song;
    auto* restore=w.findChild<QAction*>("sampleChangeSource");
    CHECK(restore);restore->trigger();workflow::pump();
    CHECK(inst.enabled && inst.font && !sample.data && !QApplication::activeModalWidget());
    w.undo();CHECK(w.song==loaded);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(inst.enabled&&!sample.data);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==loaded);
    CHECK(workflow::legacySource(w,"factory",1)&&wait([&]{return inst.enabled&&inst.font;}));
    CHECK(sample.data&&workflow::legacySource(w,"native",1)&&!inst.enabled&&!sample.data&&!inst.font);
    CHECK(w.song==initial);
    // Independent pending decodes on different tracks must both finish.
    progress("Library: concurrent and stale reads");
    auto waveRow=w.library->entry(0),bankRow=w.library->entry(1);
    CHECK(waveRow&&bankRow);
    w.install(*waveRow,0);w.install(*bankRow,2);
    auto ready=[&](int ch){return bool(w.song.tracks[ch].sample.data)||bool(w.song.rack.instruments[ch].font);};
    CHECK(wait([&]{return ready(0)&&ready(2);}));
    w.undo();w.undo();CHECK(w.song==initial);
    w.install(*waveRow,1);w.load(initial);
    QThreadPool::globalInstance()->waitForDone(5000);QApplication::processEvents();
    CHECK(w.song==initial&&!w.history.canUndo());
    if(w.mode!=View::Mixer) key(w,Qt::Key_F9);
    CHECK(w.mode==View::Mixer);
    CHECK(click("bus1") && w.track==1);
    // An audio file may disappear between discovery and the deliberate load.
    {
        const auto saved=std::make_unique<Song>(w.saved);
        CHECK(sf2.remove()&&pick("Kite")&&wait([&]{return w.status->text().startsWith("Cannot load");}));
        CHECK(w.song==initial && w.saved==*saved && w.track==1 && !w.history.canUndo());
    }
    CHECK(w.saveAs(dir+"/library-test.ayaori"));
    progress("Kinu: activate, presets and parameter edits");
    CHECK(workflow::legacySource(w,"kinu",1)&&inst.kinu&&inst.enabled);
    auto* editor=w.findChild<QDialog*>("kinuEditor");
    CHECK(editor&&editor->isVisible());
    editor->resize(976,646);editor->activateWindow();QApplication::processEvents();
    auto* next=editor->findChild<QToolButton*>("kinuNext");
    auto* morph=editor->findChild<QWidget*>("kinuMorphA");
    auto* keyboard=editor->findChild<QWidget*>("kinuKeys");
    CHECK(next&&morph&&keyboard);
    next->click();CHECK(inst.kinu==devices::KinuPresets[1].patch);
    CHECK(editor->grab().save(dir+"/Kinu.png"));
    auto before=w.song;
    auto c=morph->rect().center();drag(morph,c,c-QPoint(0,37));
    CHECK(inst.kinu->morphA>before.rack.instruments[1].kinu->morphA);
    auto modified=w.song;
    key(*editor,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==before);
    key(*editor,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==modified);
    // An automatable dial now offers both actions on right-click.
    bool typed=false;
    QObject choice;
    QTimer::singleShot(0,&choice,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        const auto actions=menu->actions();
        if(actions.size()>=2 && actions.first()->text()=="Create automation clip"
           && actions.last()->text()=="Type value…"){
            typed=true;menu->setActiveAction(actions.last());key(*menu,Qt::Key_Return);
        }else menu->close();
    });
    tap(morph,c,Qt::RightButton);CHECK(typed);
    auto* box=morph->findChild<QDoubleSpinBox*>("typeValue");
    CHECK(box&&box->isVisible());box->setValue(39);key(*box,Qt::Key_Return);
    CHECK(inst.kinu->morphA==39);
    tap(keyboard,keyboard->rect().center());
    float audio[4096]{};w.sound.pull(audio,2048);
    CHECK(*std::max_element(std::begin(audio),std::end(audio))>.001f);
    editor->resize(788,530);QApplication::processEvents();
    CHECK(editor->grab().save(dir+"/Kinu-compact.png"));
    editor->close();w.window()->activateWindow();w.setFocus();QApplication::processEvents();
    CHECK(w.grab().save(dir+"/Kinu-rack.png"));
    w.editKinu(1);workflow::pump();
    CHECK(editor->isVisible()&&inst.kinu->morphA==39);
    editor->close();w.window()->activateWindow();w.setFocus();QApplication::processEvents();
    CHECK(w.saveAs(dir+"/Kinu.ayaori")&&readSong(pathOf(w.file))==w.song);
    w.editKinu(1);workflow::pump();CHECK(editor->isVisible());
    auto* selectParam=editor->findChild<QComboBox*>("kinuTarget");
    auto* add=editor->findChild<QToolButton*>("kinuAutomate");
    CHECK(selectParam&&add);
    progress("Kinu: automation lanes");
    w.edit([&]{w.song.cycle={0,SongTicks};}); // Interior points at bars 2 through 5.
    const int mids[]={92,11,69,10500};
    for(int i=0;i<4;++i){
        selectParam->setCurrentIndex(i);
        add->click();w.window()->activateWindow();w.setFocus();QApplication::processEvents();
        const auto* curve=w.song.find({KinuTargets[i],2});
        CHECK(w.mode==View::Arrange && curve);
        CHECK(workflow::addAutomationPoint(w,curve->id,i+2,mids[i]));
        CHECK(w.song.value({KinuTargets[i],2},(i+1)*4*PPQ)==mids[i]);
        if(i==3)CHECK(w.grab().save(dir+"/Kinu-automation.png"));
        w.changeView(View::Mixer);QApplication::processEvents();
        CHECK(click("bus1") && w.track==1);
        w.editKinu(1);workflow::pump();CHECK(editor->isVisible());
    }
    CHECK(!editor->findChild<QWidget*>("kinuCutoff")->isEnabled());
    CHECK(editor->findChild<QWidget*>("kinuRelease")->isEnabled());
    auto automated=w.song;
    auto* erase=editor->findChild<QToolButton*>("kinuRemoveLane");
    CHECK(erase&&erase->isEnabled());erase->click();
    CHECK(!w.song.find({Param::Cutoff,2})&&editor->findChild<QWidget*>("kinuCutoff")->isEnabled());
    w.undo();CHECK(w.song==automated);
    editor->close();w.window()->activateWindow();w.setFocus();QApplication::processEvents();
    CHECK(w.saveAs(dir+"/Kinu-automation.ayaori"));auto project=w.file;
    w.load(Song{});w.openFile(project);CHECK(w.song==automated);
    progress("Kinu: reopen study, playback, export and touch layout");
    const auto study=copperStudy();CHECK(study.valid());
    w.load(study);CHECK(w.saveAs(dir+"/Kinu-Studio.ayaori"));
    auto saved=w.file;w.load(Song{});w.openFile(saved);CHECK(w.song==study);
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
    const auto path=tmp.filePath("Kinu.wav");
    QTimer::singleShot(0,&w,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        d->findChild<QComboBox*>("format")->setCurrentIndex(0);
        d->findChild<QLineEdit*>("destination")->setText(path);
        d->findChild<QPushButton*>("render")->click();
    });
    watchdog.start(20000);exporter->trigger();watchdog.stop();
    CHECK(w.status->text().startsWith("Exported ")&&w.song==study);
    QFile file(path);CHECK(file.open(QIODevice::ReadOnly));
    const auto wave=file.readAll();
    CHECK(wave.size()==44+4*frames&&wave.mid(44)==received);
    int peak=0;auto read=readWav(pathOf(path));
    for(auto pcm:read->pcm)peak=std::max(peak,std::abs(int(pcm)));
    CHECK(peak>2000&&peak<32767&&read->rate==48000);
    QFile out(dir+"/Kinu-Studio.wav");CHECK(out.open(QIODevice::WriteOnly)&&out.write(wave)==wave.size());
    std::printf("Kinu: two patches, slides, three curves and wet rack. Play = File Export: %d PCM samples; peak %d/32767.\n",2*frames,peak);
    auto touch=w.prefs;touch.touch=true;w.applyPreferences(touch);
    w.resize(1136,710);w.changeView(View::Arrange);QApplication::processEvents();
    if(!w.browser->isVisible())w.toggleBrowser();
    CHECK(w.browser->isVisible());tap(tabs,tabs->tabRect(1).center());
    query->setText("guitar");
    CHECK(!results->isVisible() && guide->isVisible() && guide->height()>=44);
    CHECK(w.grab().save(dir+"/library-no-matches-touch.png"));
    tap(tabs,tabs->tabRect(2).center());
    CHECK(results->isVisible()&&results->sizeHintForRow(0)==44);
    CHECK(w.grab().save(dir+"/library-touch.png"));
    // One bundle, two different roles. Neither its folder name nor its
    // manufacturer's name may match a query. An unclassified bundle still
    // must not leak into either picker. Never run this metadata fixture.
    workflow::CatalogProbe classes;
    CHECK(classes.write(QDir(plugs)));
    Folders roots;
    CHECK(roots.add(Source::Plugins,plugs)==FolderResult::Added);
    CHECK(roots.add(Source::Samples,samples)==FolderResult::Added);
    w.library->scan(roots);CHECK(wait([&]{return !w.library->scanning();}));
    const auto worker=QFileInfo(vstWorkerPath()).isExecutable();
    for(bool effect:{false,true}){
        w.picker(effect,0);workflow::pump();
        auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        CHECK(modal && modal->objectName()==(effect?"fxCatalog":"instrumentCatalog"));
        auto* text=modal->findChild<QLineEdit*>("catalogSearch");
        auto* rows=modal->findChild<QListView*>("catalogResults");
        auto* help=modal->findChild<QLabel*>("pluginGuide");
        CHECK(text && rows && help);
        CHECK(rows->model()->rowCount()==(worker?1:0));
        for(auto needle:QStringList{"Piano","Acme","Delay","VST3","Hollow",effect?"Écho":"Late"}){
            text->setText(needle);
            CHECK(!rows->model()->rowCount() && help->isVisible());
        }
        const QString good=effect?"Late":"Écho";
        text->setText(good.toUpper());
        if(worker){
            CHECK(rows->model()->rowCount()==1 && rows->model()->index(0,0).data()==good && help->isHidden());
            CHECK(rows->model()->index(0,0).flags().testFlag(Qt::ItemIsDragEnabled)==!effect);
            CHECK(modal->grab().save(dir+(effect?"/picker-effect.png":"/picker-instrument.png")));
        }else CHECK(!rows->model()->rowCount() && help->isVisible());
        modal->reject();workflow::pump();
    }
    CHECK(w.song==study && w.trustedVst.isEmpty());
    return 0;
}catch(const std::exception& e){
    std::fprintf(stderr,"Library workflow exception: %s\n",e.what());return 1;
}
} // namespace ui
