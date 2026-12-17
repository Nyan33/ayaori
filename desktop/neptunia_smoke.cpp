// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "browser.hpp"
#include "ay_host.hpp"
#include "update_service.hpp"
#include "library.hpp"
#include <QMessageBox>
#include <QCheckBox>
#include <QLineEdit>
#include <QPointer>
#include <QListView>
#include "export.hpp"
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "ui/editor.hpp"
#include "src/devices/ui/insert_list.hpp"
#include <QComboBox>
#include <QDataStream>
#include <QDial>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QInputDialog>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>
#include <QTabBar>
#include <QTemporaryDir>
#include <cmath>
#include <numbers>

namespace ui {
namespace {
constexpr double tau=2*std::numbers::pi;
// A short, original vowel. Fixed F0 and several independent harmonics keep
// this test sensitive to pitch (not just "did any audio come out?").
bool writeVoice(const QString& path){
    QFile file(path);
    if(!file.open(QFile::WriteOnly))return false;
    QDataStream out(&file);
    out.setByteOrder(QDataStream::LittleEndian);
    constexpr int frames=Rate*2;
    out.writeRawData("RIFF",4);out<<quint32(36+frames*2);out.writeRawData("WAVEfmt ",8);
    out<<quint32(16)<<quint16(1)<<quint16(1)<<quint32(Rate)<<quint32(2*Rate)<<quint16(2)<<quint16(16);
    out.writeRawData("data",4);out<<quint32(frames*2);
    for(int i=0;i<frames;++i){
        const double t=double(i)/Rate;
        const double a=tau*220*t;
        const double wave=.27*std::sin(a)+.045*std::sin(2*a)+.19*std::sin(3*a)+.07*std::sin(4*a)
                         +.09*std::sin(5*a)+.11*std::sin(6*a)+.025*std::sin(12*a);
        out<<qint16(32767*std::min({1.,t*100.,(2.-t)*100.})*wave);
    }
    return out.status()==QDataStream::Ok && file.flush();
}

// Estimate each held note from PCM, not the plug-in's own telemetry.
// A zero or stale file cannot pass even if the UI reports the right note.
double fundamental(const Sample& audio,int beat){
    if(audio.channels!=2||audio.rate!=Rate || audio.frames()<(beat+1)*Rate/2)return 0;
    const int first=beat*Rate/2+Rate/5,count=Rate/4;
    auto power=[&](double hz){
        double x=0,y=0;
        const double f=2*std::cos(tau*hz/Rate);
        for(int i=0;i<count;++i){
            const auto v=double(audio.pcm[2*(first+i)]);
            const auto t=v+f*x-y;
            y=x;x=t;
        }
        return x*x+y*y-f*x*y;
    };
    double best=1E8,hz=0;
    for(int i=180;i<=415;++i){
        const auto v=power(i);
        if(v>best){hz=i;best=v;}
    }
    const auto coarse=hz;
    for(int i=-20;i<=20;++i){
        const double fine=coarse+i*.05,v=power(fine);
        if(v>best){hz=fine;best=v;}
    }
    return hz;
}
bool silent(const Sample& audio){
    return std::all_of(audio.pcm.begin(),audio.pcm.end(),[](auto n){return n==0;});
}
// Real mixer, editor, live callback, wire and export. Detune the original
// vowel deliberately so that the three degrees are not tied at a midpoint.
int keyedVoiceSmoke(Window& w,const QString& dir){
    using namespace workflow;
    auto voice=[&](){return w.song.rack.bus[0].get<devices::Neptunia>(1);};
    w.edit([&]{w.song.tracks[0].clips[0].notes.front().fine=23;});
    w.select(1,0);w.changeView(View::Piano,0);pump();
    CHECK(w.clip().notes.size()==4 && w.clip().notes[1].pitch==60);
    tap(w.roll,w.roll->noteRect(w.clip().notes[1]).center(),Qt::RightButton);pump();
    CHECK(w.clip().notes.size()==3 && w.clip().notes[1].pitch==67);
    key(w,Qt::Key_F9);pump();CHECK(w.mixer->isVisible());
    w.mixer->inspect(0,1);pump();
    using devices::ui::InsertList;
    auto* list=dynamic_cast<InsertList*>(w.mixer->findChild<QWidget*>("insertList"));
    CHECK(list && list->isVisible() && !w.mixer->findChild<QWidget*>("voiceMixerScale"));
    const auto normal=w.size();
    const bool touch=w.prefs.touch;
    for(int width:{820,911}){
        w.prefs.touch=width==911;w.applyDensity();w.resize(width,512);pump();
        const auto label=list->bounds(1,InsertList::Name);
        CHECK(list->isVisible() && !label.isEmpty() && list->visibleRegion().contains(label));
        tap(list,label.center());pump();
        auto* drawer=effectDialog(w,0,1);
        CHECK(drawer && !drawer->isModal());
        drawer->resize(720,410);drawer->activateWindow();pump();
        auto* keyBox=drawer->findChild<QComboBox*>("neptuniaTonic");
        auto* modeBox=drawer->findChild<QComboBox*>("neptuniaScale");
        CHECK(keyBox && modeBox && keyBox->count()==12 && modeBox->count()==4);
        for(QWidget* control:std::array<QWidget*,2>{keyBox,modeBox}){
            const auto area=QRect(control->mapTo(drawer,QPoint()),control->size());
            CHECK(control->isVisible() && drawer->rect().contains(area));
            CHECK(QRegion(control->rect().adjusted(2,2,-2,-2)).subtracted(control->visibleRegion()).isEmpty());
        }
        if(width==820){
            keyBox->setFocus();
            for(int i=0;i<9;++i)key(*keyBox,Qt::Key_Down);
            drawer->close();pump();
            w.window()->activateWindow();list->setFocus();pump();
        }else{
            modeBox->setFocus();key(*modeBox,Qt::Key_Down);key(*modeBox,Qt::Key_Down);
            CHECK(drawer->grab().save(dir+"/Scale-Compact.png"));
        }
        pump();
    }
    w.prefs.touch=touch;w.applyDensity();w.resize(normal);pump();
    CHECK(voice().tonic==9 && voice().scale==2 && !voice().chromatic);
    auto* panel=dynamic_cast<::neptunia::Editor*>(w.findChild<QWidget*>("neptuniaEditor"));
    CHECK(panel && panel->isVisible());
    auto* tonic=panel->findChild<QComboBox*>("neptuniaTonic");
    auto* scale=panel->findChild<QComboBox*>("neptuniaScale");
    auto* automatic=panel->findChild<QAbstractButton*>("neptuniaChromatic");
    auto* port=panel->findChild<QSpinBox*>("neptuniaPort");
    auto* formant=panel->findChild<QDial*>("neptuniaFormant");
    CHECK(tonic && scale && automatic && port && formant);
    CHECK(tonic->currentIndex()==9 && scale->currentIndex()==2 && !automatic->isChecked());
    const QStringList keys{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    const QStringList modes{"Chromatic","Major","Natural Minor","Harmonic Minor"};
    for(int i=0;i<12;++i)CHECK(tonic->itemText(i)==keys[i]);
    for(int i=0;i<4;++i)CHECK(scale->itemText(i)==modes[i]);
    formant->setValue(0);port->setValue(18);pump();
    tap(automatic,automatic->rect().center());pump();
    CHECK(voice().chromatic && voice().port==18 && !voice().formantCents);
    auto render=[&](const QString& name){
        const auto output=pathOf(dir+"/"+name+".wav");
        ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=4*PPQ;spec.source=Bus::Mix;
        exportSong(w.song,output,spec);
        return readWav(output);
    };
    auto target=[&](int root,int mode,const QString& filename,double expected){
        tonic->setCurrentIndex(root);scale->setCurrentIndex(mode);pump();
        if(voice().tonic!=root || voice().scale!=mode ||
           tonic->currentIndex()!=root || scale->currentIndex()!=mode)return false;
        const auto sample=render(filename);
        const double hz=sample?fundamental(*sample,0):0;
        std::printf("Auto %s: %.2f Hz\n",qPrintable(filename),hz);
        return std::abs(hz-expected)<.9;
    };
    CHECK(target(9,2,"A-Natural-Minor",220.));
    CHECK(target(0,1,"C-Major",220.));
    CHECK(target(0,2,"C-Natural-Minor",233.08));
    CHECK(target(0,3,"C-Harmonic-Minor",207.65));
    w.undo();pump();
    CHECK(voice().scale==2 && scale->currentIndex()==2);
    w.undo(true);pump();
    CHECK(voice().scale==3 && scale->currentIndex()==3);
    scale->setCurrentIndex(2);port->setValue(17);pump();
    // The E natural in bar one isn't diatonic to C minor. Note-off
    // releases correction to the selected scale only while Auto is on.
    CHECK(voice().tonic==0 && voice().scale==2 && voice().port==17);
    const auto routed=render("Scale-MIDI");
    CHECK(routed && std::abs(fundamental(*routed,0)-329.63)<.9);
    CHECK(std::abs(fundamental(*routed,1)-233.08)<.9);
    tap(automatic,automatic->rect().center());pump();
    const auto manual=render("Scale-Off");
    CHECK(!voice().chromatic && voice().scale==2 && manual);
    CHECK(std::abs(fundamental(*manual,0)-329.63)<.9 && std::abs(fundamental(*manual,1)-222.94)<.9);
    tap(automatic,automatic->rect().center());pump();
    CHECK(voice().chromatic);
    auto* dialog=panel->window();
    auto* capture=dialog->findChild<QWidget*>("captureBar");
    CHECK(capture && capture->isVisible() && capture->window()==panel->window());
    CHECK(capture->height()<=50 && capture->geometry().bottom()+1==panel->geometry().top());
    w.stop();w.sound.collect();w.sound.loop(false);CHECK(w.sound.start());
    const int latency=int(::neptunia::Engine::latencyFor(Rate));
    std::array<float,1024> live{};
    bool held=false,released=false;
    for(int pos=-latency;pos<2*Rate;pos+=512){
        const int n=std::min(512,2*Rate-pos);
        w.sound.pull(live.data(),n);
        for(int i=0;i<n;++i)for(int ch=0;ch<2;++ch){
            const auto t=pos+i;
            if(t<0){CHECK(live[2*i+ch]==0.f);continue;}
            CHECK(std::abs(quantize(live[2*i+ch])-routed->pcm[t*2+ch])<=1);
        }
        if((!held && pos>=Rate/4) || (!released && pos>=3*Rate/4)){
            const auto meters=w.sound.meters();w.feedEffects(meters);
            const auto* slot=meters.bus[0].find(1);
            CHECK(slot && slot->voice.voiced);
            if(!held){CHECK(slot->voice.midiNote==64);held=true;}
            else {
                CHECK(slot->voice.midiNote==-1 && slot->voice.chromaticNote==58);
                released=true;
            }
            dialog->activateWindow();dialog->raise();pump();
            CHECK(dialog->grab().save(dir+(released?"/Scale-Auto.png":"/Scale-Override.png")));
            if(released)CHECK(w.grab().save(dir+"/Scale-Mixer.png"));
        }
    }
    CHECK(held && released);
    w.stop();dialog->close();pump();
    const auto path=dir+"/Auto-Scale.ayaori";
    CHECK(w.saveAs(path));
    const auto before=std::make_unique<Song>(w.song);
    int schema=0;CHECK(readSong(pathOf(path),&schema)==*before && schema==13);
    w.newProject();pump();CHECK(w.song.trackCount()==0);
    w.openFile(path);pump();CHECK(w.song==*before);
    const auto restored=render("Scale-Reopened");
    CHECK(restored && restored->pcm==routed->pcm);
    std::printf("C minor + MIDI override %.2f Hz, release %.2f, Auto off %.2f; live and v13 reopen matched export\n",
        fundamental(*routed,0),fundamental(*routed,1),fundamental(*manual,1));
    return 0;
}
}
int voiceSmoke(const QString& dir,const QString& pkg,const QString& pin){
    using namespace workflow;
    using devices::Neptunia;
    QTemporaryDir root;
    const auto folder=root.filePath("Studio"),source=folder+"/Vowel.wav";
    CHECK(root.isValid() && !dir.isEmpty() && QDir().mkpath(dir) && QDir().mkpath(folder));
    CHECK(writeVoice(source));
    auto owner=std::make_unique<Window>(true,root.filePath("studio.json"),folder);
    auto& w=*owner;auto* a=w.arrange;auto* r=w.roll;
    w.resize(1440,900);w.show();w.activateWindow();pump();
    CHECK(a->isVisible() && w.song.trackCount()==0);
    // Browser > Files: genuinely decode a WAV, double click, then let
    // the user explicitly place it in an empty source at its native key.
    auto* browser=w.browser;
    auto* tabs=browser->findChild<QTabBar*>("browserPages");
    CHECK(tabs);tabs->setCurrentIndex(0);pump();
    auto* tree=browser->view;
    tree->setCurrentIndex(browser->filtered->mapFromSource(browser->fs->index(source)));
    QElapsedTimer timeout;timeout.start();
    while(!browser->sample && timeout.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
    CHECK(browser->sample && browser->selection==source && tree->currentIndex().isValid());
    tree->setFocus();key(*tree,Qt::Key_Return);pump();
    CHECK(w.song.trackCount()==1 && w.song.tracks[0].sample.data==browser->sample);
    bool clicked=false;
    QTimer::singleShot(0,&w,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        for(auto* action:menu->actions())if(action->objectName()=="placeRootSample"){
            clicked=true;action->trigger();break;
        }
        menu->close();
    });
    tap(a,{60,a->cell(0,0).center().y()+8},Qt::RightButton);pump();
    CHECK(clicked && w.clip().notes.size()==1 && w.clip().notes[0].pitch==60 && w.clip().notes[0].length==4*PPQ);
    auto render=[&](const QString& name,Bus bus=Bus::Mix){
        const auto output=pathOf(dir+"/"+name+".wav");
        ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=4*PPQ;spec.source=bus;
        exportSong(w.song,output,spec,nullptr,{},{},{},w.ay->effects(w.song,true));
        return readWav(output);
    };
    const auto dry=render("Original");
    CHECK(dry && std::abs(fundamental(*dry,0)-220.)<.6);
    // A project may still contain the original MIDI Out/Neptunia pair.
    // These are not entries in a clean install's effect picker.
    w.edit([&]{
        w.song.rack.instruments[1]=devices::Instrument::midiOut();
        w.activateTrack(1,"MIDI Out");
    });
    w.select(1,0);pump();
    CHECK(w.song.trackCount()==2 && w.track==1);
    auto port=[&](int n,bool accept){
        bool shown=false;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            shown=dialog->objectName()=="midiOutRoute" && dialog->intMinimum()==1 && dialog->intMaximum()==256;
            dialog->setIntValue(n);
            if(accept)dialog->accept();else dialog->reject();
        });
        tap(a,{54,a->cell(1,0).center().y()+11});
        w.activateWindow();a->setFocus();pump();
        return shown;
    };
    CHECK(port(256,false) && w.song.rack.instruments[1].midiPort==1);
    CHECK(port(17,true) && w.song.rack.instruments[1].midiPort==17);
    sendMouse(a,a->cell(1,0).center(),QEvent::MouseButtonDblClick);pump();
    CHECK(r->isVisible() && w.track==1 && !w.slot);
    const int notes[]={64,60,67,62};
    for(int i=0;i<4;++i){
        auto point=r->noteRect({0,i*PPQ,Step,notes[i],96}).center();
        CHECK(r->gridRect().contains(point));
        tap(r,point);
        CHECK(w.clip().notes.size()==unsigned(i+1) && w.clip().notes.back().pitch==notes[i]);
    }
    std::array<float,1024> live{};
    w.sound.pull(live.data(),512);
    CHECK(std::all_of(live.begin(),live.end(),[](float v){return v==0.f;}));
    const auto stem=render("MIDI-Out",Bus(1));
    CHECK(stem && silent(*stem));
    key(w,Qt::Key_F7);pump();CHECK(a->isVisible());
    drag(a,{a->xAt(0),27},{a->xAt(4*PPQ),27},Qt::ControlModifier);
    CHECK((w.song.cycle==Cycle{0,4*PPQ}) && w.sound.looping());
    tap(a,a->cell(0,0).center());
    CHECK(w.grab().save(dir+"/Routing.png"));
    w.activateWindow();a->setFocus();pump();
    key(w,Qt::Key_F9);pump();CHECK(w.mixer->isVisible() && w.mixer->selectedBus()==0);
    auto* route=w.findChild<QPushButton*>("midiChannelPort1");
    auto* keys=w.findChild<QWidget*>("midiKeys1");
    CHECK(route && route->isVisible() && route->text()=="Port 17" && keys && keys->isVisible());
    auto chooseEffect=[&](bool effect){
        if(effect){
            auto* opener=w.mixer->findChild<QAbstractButton*>("mixerAddPlugin");
            if(!opener || !opener->isVisible())return false;
            tap(opener,opener->rect().center());
        }else w.picker(false,0);
        pump();
        auto* picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!picker)return false;
        auto* query=picker->findChild<QLineEdit*>("catalogSearch");
        auto* results=picker->findChild<QListView*>("catalogResults");
        if(!query || !results)return false;
        query->setText("Neptunia");pump();
        const int rows=results->model()->rowCount();
        if(!effect){picker->reject();pump();return rows==0;}
        if(rows!=1)return false;
        results->setCurrentIndex(results->model()->index(0,0));pump();
        return true;
    };
    auto effect=[&](bool approve){
        if(!chooseEffect(true))return false;
        auto* picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        auto* apply=picker?picker->findChild<QPushButton*>("catalogApply"):nullptr;
        if(!apply || !apply->isEnabled())return false;
        apply->click();pump();
        if(QApplication::activeModalWidget() || w.findChild<QDialog*>("ayTrust"))return false;
        if(!approve)return true;
        if(w.song.rack.bus[0].count)return true; // Exact official release: no decision needed.
        auto* review=w.findChild<QAction*>("reviewAyInstall");
        if(!review)return false;
        review->trigger();pump();
        auto* panel=w.findChild<QDialog*>("ayTrust");
        if(!panel || !panel->isVisible() || panel->isModal())return false;
        panel->findChild<QCheckBox*>("rememberAyBuild")->setChecked(true);
        panel->findChild<QPushButton*>("approveAyBuild")->click();
        pump();return true;
    };
    if(pkg.isEmpty())w.edit([&]{w.song.rack.bus[0].insert(0,devices::Fx::Neptunia);});
    else{
        Folders folders;
        folders.systemVst3=false;
        CHECK(folders.add(Source::Plugins,pkg)==FolderResult::Added);
        const auto scan=discover(folders,std::make_shared<std::atomic_bool>(false),{});
        CHECK(std::any_of(scan.entries.begin(),scan.entries.end(),[&](const auto& e){
            return e.location==pkg && e.ayId=="org.ayaori.neptunia" && e.ayPin==pin &&
                e.role==Role::Effect && pluginEntry(e);}));
        w.library->scan(folders);
        QElapsedTimer scanner;scanner.start();
        while(w.library->scanning() && scanner.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
        CHECK(!w.library->scanning() && chooseEffect(false));
        const bool official=updates::verifiedPinnedPlugin(pkg,"org.ayaori.neptunia","1.0.0");
        CHECK(!QFileInfo::exists(w.settingsPath+".abi2.json"));
        CHECK(effect(false));
        CHECK(w.song.rack.bus[0].count==int(official));
        CHECK(QFileInfo::exists(w.settingsPath+".abi2.json")==official);
        if(!official)CHECK(effect(true));
        CHECK(w.song.rack.bus[0].count==1 &&
            w.song.rack.bus[0].get<devices::Neptunia>(1).binarySha==pin.toStdString());
        if(official)std::puts("Pinned Neptunia: first picker click opened editor without a trust question.");
    }
    w.mixer->inspect(0,1);w.editEffect(0,1);pump();
    auto* dialog=w.findChild<QDialog*>("neptuniaDialog");
    auto* panel=dynamic_cast<::neptunia::Editor*>(w.findChild<QWidget*>("neptuniaEditor"));
    CHECK(dialog && panel && panel->isVisible() && panel->port()==1);
    const auto& chain=w.song.rack.bus[0];
    CHECK(chain.count==1 && chain.find(1) && chain.find(1)->type()==devices::Fx::Neptunia);
    auto voice=[&](){return std::get<Neptunia>(w.song.rack.bus[0].find(1)->settings);};
    const auto mismatch=render("Wrong-Port");
    CHECK(mismatch && mismatch->pcm==dry->pcm);
    auto* in=panel->findChild<QSpinBox*>("neptuniaPort");
    auto* shift=panel->findChild<QDial*>("neptuniaPitch");
    auto* formant=panel->findChild<QDial*>("neptuniaFormant");
    CHECK(in && shift && formant);
    in->setValue(17);pump();CHECK(voice().port==17);
    w.undo();pump();CHECK(voice().port==1 && panel->port()==1);
    w.undo(true);pump();CHECK(voice().port==17 && panel->port()==17);
    const auto pitched=render("Correct-Port");
    CHECK(pitched && pitched->pcm.size()==dry->pcm.size());
    for(int beat=0;beat<4;++beat){
        const double f=fundamental(*pitched,beat);
        std::printf("Port 17, MIDI %d: %.2f Hz\n",notes[beat],f);
        CHECK(std::abs(f-440.*std::exp2((notes[beat]-69)/12.))<1.);
    }
    shift->setValue(200);pump();CHECK(voice().transposeCents==200);
    const auto transposed=render("Pitch+2");
    CHECK(transposed && std::abs(fundamental(*transposed,0)-369.99)<1.);
    sendMouse(shift,shift->rect().center(),QEvent::MouseButtonDblClick);pump();
    CHECK(voice().transposeCents==0);
    formant->setValue(350);pump();CHECK(voice().formantCents==350);
    const auto raised=render("Formant+3.5");
    CHECK(raised && raised->pcm!=pitched->pcm && std::abs(fundamental(*raised,0)-329.63)<1.);
    if(!pkg.isEmpty()){
        CHECK(voice().binarySha==pin.toStdString() && !dialog->isModal());
        QPointer<QDialog> previous(dialog);
        dialog->close();pump();CHECK(!previous || !previous->isVisible());
        w.editEffect(0,1);pump();
        auto* reopened=effectDialog(w,0,1);CHECK(reopened && reopened->isVisible() && !reopened->isModal());
        in=reopened->findChild<QSpinBox*>("neptuniaPort");CHECK(in);
        in->setValue(18);pump();
        const auto across=render("Different-Port");
        CHECK(across && std::abs(fundamental(*across,0)-220.)<1.);
        in->setValue(17);pump();reopened->close();pump();
        auto chooseSlot=[&](Window& studio,int position){
            QAbstractButton* button=nullptr;
            for(auto* candidate:studio.mixer->findChildren<QAbstractButton*>())
                if(candidate->isVisible() && candidate->property("fxRow").isValid() &&
                   candidate->property("fxRow").toInt()==position)button=candidate;
            if(!button)return false;
            tap(button,button->rect().center());pump();
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            auto* item=menu?menu->findChild<QAction*>("insert_org.ayaori.neptunia"):nullptr;
            if(!item || !item->isEnabled() || menu->findChild<QAction*>("add_neptunia"))return false;
            menu->close();item->trigger();pump();
            return !QApplication::activeModalWidget() && !studio.findChild<QDialog*>("ayTrust");
        };
        CHECK(chooseSlot(w,6));
        CHECK(w.song.rack.bus[0].count==2 && w.song.rack.bus[0].row(1)==6);
        auto* duplicate=effectDialog(w,0,2);CHECK(duplicate && duplicate->isWindow() && !duplicate->isModal());
        duplicate->close();pump();
        w.edit([&]{w.song.rack.bus[0].entries[1].mix=0;});
        const auto stacked=render("Stacked");
        CHECK(stacked && stacked->pcm==raised->pcm);
        w.edit([&]{w.song.rack.bus[0].entries[1].power(false);});
        const auto bypass=render("Bypass-second");
        CHECK(bypass && bypass->pcm==raised->pcm);
        const auto save=root.filePath("External-Neptunia.ayaori");
        CHECK(w.saveAs(save));
        auto reload=std::make_unique<Song>(readSong(pathOf(save)));
        CHECK(reload->rack.bus[0]==w.song.rack.bus[0]);
        w.openFile(save);pump();
        const auto replay=render("Reopened");
        CHECK(replay && replay->pcm==raised->pcm);
        // Existing permission, but no project or running instance.
        {
            auto again=std::make_unique<Window>(true,root.filePath("studio.json"),folder);
            again->resize(1440,900);again->show();again->activateWindow();pump();
            Folders paths;paths.systemVst3=false;
            CHECK(paths.add(Source::Plugins,pkg)==FolderResult::Added);
            again->library->scan(paths);
            QElapsedTimer scanner;scanner.start();
            while(again->library->scanning() && scanner.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
            CHECK(!again->library->scanning());
            key(*again,Qt::Key_F9);pump();again->mixer->inspect(devices::Master);pump();
            CHECK(!again->ay->effectReady(pin.toStdString()) && chooseSlot(*again,6));
            auto& master=again->song.rack.bus[devices::Master];
            CHECK(master.count==1 && master.row(0)==6 && again->ay->effectReady(pin.toStdString()));
            CHECK(effectDialog(*again,devices::Master,1));
        }
        // A fresh user profile is not authorized by the saved project.
        auto cleanOwner=std::make_unique<Window>(true,root.filePath("no-grants.json"),folder);
        auto& clean=*cleanOwner;clean.resize(1440,900);clean.show();pump();
        clean.openFile(save);pump();
        CHECK(clean.song.rack.bus[0]==w.song.rack.bus[0] && !clean.ay->effectReady(pin.toStdString()));
        const auto rejected=pathOf(dir+"/Unapproved.wav");
        ExportSpec exact;exact.end=4*PPQ;exact.encoding=Encoding::Pcm16;exact.source=Bus::Mix;
        bool refused=false;
        try{exportSong(clean.song,rejected,exact,nullptr,{},{},{},clean.ay->effects(clean.song,true));}
        catch(const std::runtime_error&){refused=true;}
        CHECK(refused && !std::filesystem::exists(rejected));
        // Reinstalling the same trusted binary can relink without rebuilding
        // either slot, changing musical settings, or detaching the source.
        auto noGrant=std::unique_ptr<Plan>(new Plan(clean.compileLive(clean.song)));
        auto inactive=std::make_unique<devices::Player>(*noGrant);
        CHECK(inactive->latencyFrames()==0);
        std::puts("External Neptunia: exact WAV after reopen; unapproved project dry, export refused.");
        return 0;
    }
    // Compare the actual live sink with the matching boundary conditions.
    // The end of a one-shot has silence ahead. A wrapping loop has a
    // different next input during pitch analysis, before the clock wraps.
    const int latency=int(::neptunia::Engine::latencyFor(Rate));
    w.stop();w.sound.collect();w.sound.loop(false);CHECK(w.sound.start());
    for(int pos=-latency;pos<2*Rate;pos+=512){
        const int n=std::min(512,2*Rate-pos);
        w.sound.pull(live.data(),n);
        for(int i=0;i<n;++i)for(int ch=0;ch<2;++ch){
            const auto t=pos+i;
            if(t<0){CHECK(live[2*i+ch]==0.f);continue;}
            CHECK(std::abs(quantize(live[2*i+ch])-raised->pcm[t*2+ch])<=1);
        }
    }
    const auto plan=std::make_unique<Plan>(compile(w.song));
    auto player=std::make_unique<devices::Player>(*plan);
    std::vector<float> pass(2*(2*Rate+4096+512));
    player->render(*plan,0,int(pass.size()/2),pass.data(),true);
    w.stop();w.sound.collect();w.sound.loop(true);CHECK(w.sound.start());
    bool captured=false;
    for(int pos=-latency;pos<2*Rate+4096;pos+=512){
        w.sound.pull(live.data(),512);
        for(int i=0;i<512;++i)for(int ch=0;ch<2;++ch){
            const auto t=pos+i;
            if(t<0){CHECK(live[2*i+ch]==0.f);continue;}
            CHECK(live[2*i+ch]==pass[t*2+ch]);
            if(t<2*Rate-latency)CHECK(std::abs(quantize(live[2*i+ch])-raised->pcm[t*2+ch])<=1);
        }
        const auto levels=w.sound.meters();
        w.feedEffects(levels);
        if(!captured && pos>=Rate/4){
            auto* slot=levels.bus[0].find(1);
            CHECK(slot && slot->voice.voiced && slot->voice.midiNote==64);
            dialog->activateWindow();dialog->raise();pump();
            w.refresh();pump();
            CHECK(keys->property("heldNotes").toInt()==1);
            CHECK(dialog->grab().save(dir+"/Neptunia.png"));
            CHECK(w.grab().save(dir+"/Mixer.png"));
            captured=true;
        }
    }
    CHECK(captured && w.sound.position()>=4096 && w.sound.position()<4096+512);
    w.stop();dialog->close();pump();
    CHECK(keys->property("heldNotes").toInt()==0);
    using devices::ui::InsertList;
    auto* list=dynamic_cast<InsertList*>(w.mixer->findChild<QWidget*>("insertList"));
    CHECK(list && list->isVisible() && w.effectEditors.isEmpty());
    tap(list,list->bounds(1,InsertList::Name).center());pump();
    dialog=effectDialog(w,0,1);
    CHECK(dialog);
    panel=dynamic_cast<::neptunia::Editor*>(dialog->findChild<QWidget*>("neptuniaEditor"));
    CHECK(panel && panel->port()==17 && panel->parameters().formantSemitones==3.5f);
    dialog->close();pump();
    auto* sender=w.findChild<QPushButton*>("bus1");
    CHECK(sender && sender->isVisible());
    tap(sender,sender->rect().center());pump();
    auto* portBox=w.findChild<QSpinBox*>("midiOutPort");
    auto* destinations=w.findChild<QLabel*>("midiDestinations");
    CHECK(portBox && portBox->isVisible() && destinations && destinations->text().contains("Vowel"));
    CHECK(w.grab().save(dir+"/MIDI-Out.png"));
    portBox->setValue(256);pump();
    CHECK(w.song.rack.instruments[1].midiPort==256 && route->text()=="Port 256");
    CHECK(destinations->text().contains("No receiver"));
    w.undo();pump();
    CHECK(w.song.rack.instruments[1].midiPort==17 && route->text()=="Port 17");
    const auto song=std::make_unique<Song>(w.song);
    const auto path=dir+"/Vocal-Routing.ayaori";
    CHECK(w.saveAs(path));
    w.activateWindow();w.setFocus();pump();
    key(w,Qt::Key_N,Qt::ControlModifier);pump();
    CHECK(w.song.trackCount()==0 && a->isVisible());
    w.openFile(path);pump();CHECK(w.song==*song && w.song.rack.instruments[1].midiPort==17);
    const auto restored=render("Reopened");
    CHECK(restored && restored->pcm==raised->pcm);
    std::puts("WAV -> placement -> silent MIDI Out -> Neptunia -> port mismatch/control match -> separate Pitch/Formant -> Play -> reload");
    return keyedVoiceSmoke(w,dir);
}
} // namespace ui
