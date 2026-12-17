// SPDX-License-Identifier: GPL-3.0-only
#include "first_run_wizard.hpp"
#include "first_run_state.hpp"
#include "first_run_themes.hpp"
#include "smoke_input.hpp"
#include "startup.hpp"
#include "window.hpp"
#include <QDialog>
#include <QFile>
#include <QMenu>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <memory>
#include <tuple>
#include <utility>

namespace ui::setup {
namespace {
using updates::Product;
using updates::Result;

void events(){
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
}
QAbstractButton* button(QWidget* parent,QString name){
    return parent?parent->findChild<QAbstractButton*>(name):nullptr;
}
bool click(QWidget* parent,QString name){
    auto* key=button(parent,name);
    if(!key||!key->isVisible()||!key->isEnabled()){
        std::fprintf(stderr,"unavailable: %s\n",qPrintable(name));
        return false;
    }
    if(auto* view=parent->findChild<QScrollArea*>()) {
        if(view->widget()->isAncestorOf(key))view->ensureWidgetVisible(key,2,2);
    }
    tap(key,key->rect().center());
    events();return true;
}
bool action(Window& w,QString name){
    auto* item=w.optionsMenu->findChild<QAction*>(name);
    if(!item||!item->isEnabled())return false;
    item->trigger();events();return true;
}
QDialog* visible(Window& w,QString name="studioSetup"){
    for(auto* q:w.findChildren<QDialog*>(name))if(q->isVisible())return q;
    return nullptr;
}

struct Probe {
    Ports ports;
    QString root,checkedRoot,installationRoot;
    QStringList ids;
    int chooses=0,checks=0,installs=0,cancels=0,exits=0;
    bool cancelPicker=false;
    updates::Done checked,installed;
    updates::Progress progress;
    explicit Probe(QString folder):root(std::move(folder)){
        ports.catalog=[] {return updates::Service::catalog();};
        ports.chooseDirectory=[this](QWidget*,QString){
            ++chooses;return cancelPicker?QString{}:root;
        };
        ports.check=[this](QString dir,updates::Done done){
            ++checks;checkedRoot=dir;checked=std::move(done);return true;
        };
        ports.install=[this](QStringList selection,QString dir,updates::Done done,updates::Progress p){
            ++installs;ids=selection;installationRoot=dir;installed=std::move(done);progress=std::move(p);
            return true;
        };
        ports.cancel=[this]{++cancels;};
        ports.exitStartup=[this]{++exits;};
    }
    void commit(Result result){
        std::exchange(installed,{})(std::move(result));events();
    }
};

struct Run {
    StartupSplash splash;
    // Keep the large Studio/monitor fixture off the test thread's stack.
    // Several scenarios here can get separate slots in a single frame.
    std::unique_ptr<Window> window;
    Window& studio;
    int enters=0;
    Run(const QString& path,Probe& probe,bool reduced=true)
        :splash(reduced),window(std::make_unique<Window>(true,path,QFileInfo(path).absolutePath())),
         studio(*window){
        splash.show();splash.advance(StartupStage::Preferences,false);
        splash.advance(StartupStage::Workspace,false);
        studio.resize(1024,640);
        activate(studio,splash,reduced,[this]{++enters;studio.show();splash.hide();},&probe.ports);
        events();
    }
    QDialog* dialog(){return visible(studio);}
};
}

int smoke(const QString& dir){
    std::fprintf(stderr,"first-run smoke: Qt %s, %s\n",qVersion(),qPrintable(QApplication::platformName()));
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    QTemporaryDir profile;
    CHECK(profile.isValid());
    const auto path=profile.filePath("preferences.json");
    Probe probe(profile.filePath("Instruments"));
    CHECK(QDir().mkpath(probe.root));
    const auto snapshot=[&](QWidget* q,QString name)->bool{
        if(!q||!q->isVisible())return false;
        events();
        if(auto* view=q->findChild<QScrollArea*>()){
            auto* title=view->findChild<QLabel*>("setupTitle");
            auto* desc=view->findChild<QLabel*>("setupDescription");
            if(!title || !desc || !title->isVisible() || !desc->isVisible()
               || title->width()<view->viewport()->width()-20 || title->height()<title->fontMetrics().height()
               || desc->width()<view->viewport()->width()-20 || desc->height()<desc->fontMetrics().height())return false;
            if(auto* key=button(q,"setupInstall");key&&key->isVisible()&&!q->rect().contains(
                QRect(key->mapTo(q,QPoint(0,0)),key->size())))return false;
        }
        return q->grab().save(QDir(dir).filePath(name+".png"));
    };
    qApp->setQuitOnLastWindowClosed(false);
    CHECK(State::read(path).autoOpen());
    {
        QTemporaryDir fresh;CHECK(fresh.isValid());
        const auto local=fresh.filePath("preferences.json");
        Probe quiet(fresh.path());
        for(int pass=0;pass<4;++pass){
            Run run(local,quiet);
            auto* wizard=run.dialog();
            CHECK(wizard && !run.enters && !run.studio.isVisible());
            if(!pass){
                CHECK(click(wizard,"setupNext") && click(wizard,"setupUpdates"));
                CHECK(click(wizard,"setupNext") && click(wizard,"setupTheme-sakura-milk"));
                CHECK(click(wizard,"setupExit"));
            }else{
                CHECK(button(wizard,"setupTheme-sakura-milk")->isChecked());
                if(pass==1)wizard->close(); // Native close request, as with Alt+F4.
                if(pass==2)key(*wizard,Qt::Key_Escape);
                if(pass==3)CHECK(click(wizard,"setupLater"));
                events();
            }
            const auto draft=State::read(local);
            CHECK(!run.dialog() && !quiet.checks && !quiet.installs && !quiet.chooses);
            CHECK(draft.page==Page::Themes && draft.updates && !draft.checkOnLaunch());
            if(pass==3){
                CHECK(quiet.exits==3 && run.enters==1 && run.studio.isVisible());
                CHECK(draft.status==Status::Later && !draft.autoOpen());
                CHECK(action(run.studio,"studioSetupAction"));
                CHECK(run.dialog() && !button(run.dialog(),"setupExit"));
                run.dialog()->close();events();
                CHECK(!run.dialog() && quiet.exits==3 && run.studio.isVisible());
            }else{
                CHECK(quiet.exits==pass+1 && !run.enters && !run.studio.isVisible());
                CHECK(draft.status==Status::Started && draft.autoOpen());
                CHECK(!QFileInfo::exists(local));
            }
        }
    }
    {
        Run run(path,probe);
        auto* wizard=run.dialog();
        CHECK(wizard && !run.studio.isVisible() && !run.splash.isVisible());
        CHECK(probe.checks==0 && State::read(path).page==Page::Welcome);
        CHECK(!button(wizard,"setupVoice")&&!button(wizard,"setupTextOnly"));
        CHECK(!wizard->findChild<QLabel*>("setupCaption"));
        CHECK(!button(wizard,"setupBack")->isVisible());
        CHECK(wizard->findChild<QLabel*>("setupTitle")->text()=="Welcome to Ayaori Studio");
        CHECK(button(wizard,"setupNext")->text()=="Continue");
        auto headerFits=[&]{
            events();
            auto* brand=wizard->findChild<QLabel*>("setupBrand");
            auto* exitKey=button(wizard,"setupExit");
            auto* skip=button(wizard,"setupLater");
            if(!brand || !exitKey || !skip)return false;
            const auto mark=setupMarkRect(wizard->size());
            const auto box=[&](QWidget* w){return QRect(w->mapTo(wizard,QPoint()),w->size());};
            if(!wizard->rect().contains(box(exitKey)) || box(skip).intersects(box(exitKey)) ||
               std::abs(box(exitKey).center().y()-mark.center().y())>1)return false;
            return !brand->isVisible() ||
                (box(brand).left()>mark.right() && box(brand).right()<box(skip).left() &&
                 std::abs(box(brand).center().y()-mark.center().y())<=1 &&
                 brand->width()>=brand->fontMetrics().horizontalAdvance(brand->text()));
        };
        for(auto size:{QSize(1024,768),QSize(640,512),QSize(512,384),QSize(1366,728)}){
            wizard->resize(size);CHECK(headerFits());
        }
        wizard->showMaximized();CHECK(headerFits());
        wizard->showNormal();CHECK(headerFits());
        wizard->resize(1080,690);events();
        CHECK(snapshot(wizard,"Welcome"));
        key(*button(wizard,"setupNext"),Qt::Key_Space);
        CHECK(snapshot(wizard,"Updates"));
        CHECK(!button(wizard,"setupUpdates")->isChecked());
        CHECK(click(wizard,"setupBack") && click(wizard,"setupNext"));
        CHECK(click(wizard,"setupNext"));
        CHECK(firstRunThemes().size()==6);
        CHECK(snapshot(wizard,"Themes"));
        QSet<QRgb> backgrounds,rails;
        for(const auto& t:firstRunThemes()){
            CHECK(click(wizard,"setupTheme-"+t.id));
            CHECK(qApp->palette().color(QPalette::Window)==t.chassis);
            CHECK(State::read(path).theme==t.id);
            auto* rail=wizard->findChild<QWidget*>("setupSteps");
            CHECK(rail && rail->isVisible());
            const auto body=wizard->grab(QRect(8,94,5,5)).toImage().pixelColor(1,1);
            const auto step=rail->grab(QRect(10,10,5,5)).toImage().pixelColor(1,1);
            backgrounds.insert(body.rgb());rails.insert(step.rgb());
            const bool light=t.chassis.lightness()>160;
            CHECK((body.lightness()>150)==light && (step.lightness()>150)==light);
            CHECK(wizard->findChild<QLabel*>("setupBrand")->palette().color(QPalette::WindowText)==t.text);
        }
        CHECK(backgrounds.size()==6 && rails.size()==6);
        CHECK(click(wizard,"setupTheme-sakura-milk"));
        CHECK(snapshot(wizard,"Sakura"));
        CHECK(click(wizard,"setupNext"));
        CHECK(!button(wizard,"setupInstall")->isEnabled());
        for(const auto& item:updates::Service::catalog()){
            auto* key=button(wizard,"setupPick-"+item.id);
            CHECK(key && key->isEnabled()==item.available);
            CHECK(!item.role.isEmpty() && key->accessibleDescription().startsWith(item.role));
            if(item.id=="blanc-forge")CHECK(item.role=="Instrument · Drum kit");
            if(item.id=="kinu")CHECK(item.role=="Instrument · Wavetable synth");
            if(item.id=="neptunia")CHECK(item.role=="Effect · Pitch correction");
            const auto release=key->property("releaseState").toString();
            CHECK(!release.isEmpty());
            if(!item.version.isEmpty())CHECK(release.contains(item.version));
            if(!item.available && item.reason.size()<=22)CHECK(release.contains(item.reason));
        }
        CHECK(snapshot(wizard,"Sakura-Plugins"));
        auto* list=wizard->findChild<QScrollArea*>();CHECK(list);
        list->ensureWidgetVisible(button(wizard,"setupPick-blanc-forge"));
        CHECK(snapshot(wizard,"Plugin-Roles"));
        CHECK(click(wizard,"setupInfo-ivory-cart"));
        CHECK(snapshot(visible(run.studio,"setupProductDetails"),"About-Ivory"));
        CHECK(click(visible(run.studio,"setupProductDetails"),"setupCloseHelp"));
        CHECK(click(wizard,"setupInfo-ginny"));
        auto* details=visible(run.studio,"setupProductDetails");
        CHECK(details && snapshot(details,"About-Ginny"));
        CHECK(click(details,"setupCloseHelp"));
        CHECK(!visible(run.studio,"setupProductDetails"));
        CHECK(click(wizard,"setupNext"));
        CHECK(State::read(path).status==Status::Complete);
        CHECK(click(wizard,"setupNext"));
        CHECK(!run.dialog() && run.studio.isVisible() && run.enters==1);
        CHECK(probe.checks==0 && !probe.installs && !probe.chooses);
        CHECK(readPreferences(path).theme==Theme::SakuraMilk);
    }
    {
        Run run(path,probe);auto& w=run.studio;
        CHECK(!run.dialog() && w.isVisible() && run.enters==1 && !probe.checks);
        CHECK(action(w,"studioSetupAction"));
        QPointer<QDialog> wizard=run.dialog();
        CHECK(wizard && State::read(path).status==Status::Complete);
        CHECK(click(wizard,"setupLater"));
        CHECK(State::read(path).status==Status::Complete);
        CHECK(action(w,"studioSetupAction"));
        wizard=run.dialog();
        CHECK(click(wizard,"setupNext")); // Welcome → Updates
        CHECK(click(wizard,"setupUpdates")&&State::read(path).updates);
        CHECK(!State::read(path).checkOnLaunch());
        CHECK(click(wizard,"setupNext")); // Updates → Appearance
        wizard->resize(1080,720);events();
        for(int i=0;i<8;++i)
            CHECK(click(wizard,i%2?"setupTheme-blackout":"setupTheme-midnight-navy"));
        // Rapid changes no longer interrupt or dismiss setup.
        CHECK(wizard && w.isVisible() && State::read(path).theme=="blackout");
        CHECK(snapshot(wizard,"Blackout"));
        CHECK(click(wizard,"setupLater"));
        CHECK(!wizard && run.enters==1 && w.isVisible());
        CHECK(State::read(path).status==Status::Later && State::read(path).theme=="blackout");
        CHECK(!State::read(path).checkOnLaunch());
        CHECK(action(w,"studioSetupAction"));wizard=run.dialog();
        CHECK(wizard&&button(wizard,"setupTheme-blackout")->isChecked());
        CHECK(click(wizard,"setupNext"));
        wizard->resize(1080,750);events();
        CHECK(snapshot(wizard,"Blackout-Plugins"));
        for(const auto id:{QString("ivory-cart"),QString("noref")}){
            CHECK(click(wizard,"setupInfo-"+id));
            auto* details=visible(w,"setupProductDetails");
            CHECK(details);
            QString description;
            for(const auto& item:updates::Service::catalog())if(item.id==id)description=item.description;
            CHECK(!description.isEmpty());
            const auto labels=details->findChildren<QLabel*>();
            CHECK(std::any_of(labels.begin(),labels.end(),[&](const QLabel* label){
                return label->text()==description;
            }));
            key(*details,Qt::Key_Escape);events();
            CHECK(!visible(w,"setupProductDetails"));
        }
        // Honour the actual offline catalog. Not every target has pinned builds.
        QStringList installers;
        for(const auto& p:updates::Service::catalog())if(p.available)installers.append(p.id);
        if(installers.size()>=2){
            const auto one=installers[0],two=installers[1];
            CHECK(click(wizard,"setupPick-"+one));
            probe.cancelPicker=true;
            CHECK(click(wizard,"setupInstall"));
            CHECK(probe.chooses==1 && probe.installs==0 && State::read(path).root.isEmpty());
            probe.cancelPicker=false;
            CHECK(click(wizard,"setupInstall"));
            CHECK(probe.chooses==2 && probe.installs==1 && probe.ids==QStringList{one});
            CHECK(probe.installationRoot==probe.root);
            CHECK(!button(wizard,"setupNext")->isEnabled()&&!button(wizard,"setupBack")->isEnabled());
            CHECK(!button(wizard,"setupLater")->isEnabled());
            probe.progress(one,38);events();
            auto* cancel=button(wizard,"setupCancelTransfer");
            CHECK(cancel->isVisible() && wizard->rect().contains(QRect(cancel->mapTo(wizard,QPoint(0,0)),cancel->size())));
            CHECK(snapshot(wizard,"Installing"));
            key(*wizard,Qt::Key_Escape);wizard->close();events();
            CHECK(wizard&&wizard->isVisible());
            CHECK(click(wizard,"setupCancelTransfer")&&probe.cancels==1);
            CHECK(!button(wizard,"setupNext")->isEnabled());
            Result cancelled;cancelled.cancelled=true;probe.commit(cancelled);
            CHECK(w.prefs.folders.paths(Source::Plugins).isEmpty());
            CHECK(button(wizard,"setupNext")->isEnabled());
            CHECK(click(wizard,"setupInstall")&&probe.chooses==2);
            Result failed;failed.message="Verification failed.";probe.commit(failed);
            CHECK(wizard->findChild<QLabel*>("setupStatus")->text()=="Verification failed.");
            CHECK(w.prefs.folders.paths(Source::Plugins).isEmpty());
            CHECK(click(wizard,"setupInstall")&&probe.chooses==2);
            Result ok;ok.ok=true;ok.installed={one};probe.commit(ok);
            CHECK(w.prefs.folders.paths(Source::Plugins)==QStringList{probe.root});
            CHECK(click(wizard,"setupPick-"+two)&&click(wizard,"setupInstall"));
            CHECK(probe.ids==QStringList{two} && probe.chooses==2 && probe.installationRoot==probe.root);
            ok.installed={two};probe.commit(ok);
            CHECK(readPreferences(path).folders.paths(Source::Plugins)==QStringList{probe.root});
        }
        CHECK(click(wizard,"setupNext"));
        CHECK(State::read(path).checkOnLaunch()&&probe.checks==0);
        CHECK(snapshot(wizard,"Complete"));
        CHECK(wizard->findChild<QLabel*>("setupTitle")->text()=="OK! All set :D");
        const auto limit=4000;
        QElapsedTimer wait;wait.start();
        while(wizard && wait.elapsed()<limit){events();QThread::msleep(8);}
        CHECK(!wizard && w.isVisible() && run.enters==1);
    }
    {
        Run run(path,probe);
        CHECK(!run.dialog()&&probe.checks==1&&probe.checked);
        CHECK(probe.checkedRoot==State::read(path).root);
        const auto previous=probe.installs;
        Product app;app.id="studio";app.name="Ayaori Studio";app.available=app.studio=true;
        app.installedVersion="0.1.0";app.version="0.2.0";
        auto plugin=updates::Service::catalog().front();plugin.available=true;
        Result offer;offer.ok=true;offer.products={app,plugin};
        std::exchange(probe.checked,{})(offer);events();
        auto* update=visible(run.studio,"setupUpdatePrompt");
        CHECK(update&&probe.installs==previous&&!button(update,"setupVoice"));
        CHECK(update->findChild<QLabel*>("setupTitle")->text()=="Updates available");
        CHECK(snapshot(update,"Approval"));
        CHECK(click(update,"setupPick-"+plugin.id));
        CHECK(click(update,"setupInstall")&&probe.ids==QStringList{"studio"});
        Result ok;ok.ok=true;ok.studioStaged=profile.path();probe.commit(ok);
        CHECK(button(update,"setupOpenFolder")->isVisible());
        CHECK(click(update,"setupLater")&&!visible(run.studio,"setupUpdatePrompt"));
        CHECK(action(run.studio,"studioCheckUpdates")&&probe.checks==2);
        std::exchange(probe.checked,{})(offer);events();
        update=visible(run.studio,"setupUpdatePrompt");
        CHECK(click(update,"setupLater")&&probe.installs==previous+1);
    }
    {
        QTemporaryDir fresh;CHECK(fresh.isValid());
        const auto small=fresh.filePath("preferences.json");
        Probe quiet(fresh.path());Run run(small,quiet,false);
        QElapsedTimer timer;timer.start();
        while(!run.dialog() && timer.elapsed()<4000){events();QThread::msleep(8);}
        auto* wizard=run.dialog();CHECK(wizard&&!run.splash.isVisible());
        wizard->resize(390,640);events();
        CHECK(snapshot(wizard,"Compact-welcome"));
        CHECK(click(wizard,"setupNext")&&click(wizard,"setupNext"));
        CHECK(snapshot(wizard,"Compact-themes"));
        CHECK(click(wizard,"setupTheme-silver-desk")&&click(wizard,"setupNext"));
        CHECK(snapshot(wizard,"Compact-plugins"));
        auto* scroll=wizard->findChild<QScrollArea*>();
        CHECK(scroll&&scroll->horizontalScrollBar()->maximum()==0);
        CHECK(click(wizard,"setupInfo-ivory-cart"));
        CHECK(click(visible(run.studio,"setupProductDetails"),"setupCloseHelp"));
        CHECK(click(wizard,"setupLater"));
        CHECK(run.enters==1&&run.studio.isVisible()&&State::read(small).status==Status::Later);
        CHECK(!quiet.checks && !quiet.installs);
    }
    for(const auto& [page,expected,status]:{
        std::tuple{QString("guide"),Page::Welcome,QString("started")},
        std::tuple{QString("guide"),Page::Welcome,QString("later")},
        std::tuple{QString("themes"),Page::Themes,QString("started")},
        std::tuple{QString("plugins"),Page::Plugins,QString("started")}}){
        // Migrate old progress even if the retired option was enabled.
        QTemporaryDir legacy;CHECK(legacy.isValid());
        const auto local=legacy.filePath("preferences.json");
        QFile raw(legacy.filePath("studio-setup.json"));CHECK(raw.open(QIODevice::WriteOnly));
        const auto root=QDir(legacy.path()).filePath("Instruments");
        CHECK(QDir().mkpath(root));
        const QJsonObject old{{"version",1},{"page",page},{"status",status},
            {"audioGuide",true},{"checkUpdates",true},{"theme","blackout"},
            {"pluginRoot",root},{"selected",QJsonArray{"ginny"}}};
        const auto bytes=QJsonDocument(old).toJson();
        CHECK(raw.write(bytes)==bytes.size());raw.close();
        const auto before=State::read(local);
        CHECK(before.page==expected && before.theme=="blackout" &&
              before.selected==QStringList{"ginny"} && before.root==root && before.updates);
        CHECK(!before.checkOnLaunch());
        Probe v1(legacy.path());Run run(local,v1);
        if(status=="later"){
            CHECK(!run.dialog() && run.enters==1);
            CHECK(action(run.studio,"studioSetupAction"));
        }else CHECK(run.enters==0 && !run.studio.isVisible());
        CHECK(run.dialog() && !button(run.dialog(),"setupVoice"));
        CHECK(raw.open(QIODevice::ReadOnly));
        const auto saved=QJsonDocument::fromJson(raw.readAll()).object();raw.close();
        CHECK(saved.value("version").toInt()==2 && !saved.contains("audioGuide"));
        CHECK((expected!=Page::Welcome || saved.value("page").toString()=="welcome"));
        const auto restarted=State::read(local);
        CHECK(restarted.page==expected && restarted.theme=="blackout" &&
              restarted.selected==QStringList{"ginny"} && restarted.root==root && restarted.updates);
        CHECK(v1.checks==0 && v1.chooses==0 && v1.installs==0);
    }
    {
        QTemporaryDir existing;CHECK(existing.isValid());
        const auto local=existing.filePath("preferences.json");
        CHECK(writePreferences(local,Preferences{}));
        Probe old(existing.path());Run run(local,old);
        CHECK(run.enters==1&&!run.dialog()&&old.checks==0);
        QFile newer(existing.filePath("studio-setup.json"));CHECK(newer.open(QIODevice::WriteOnly));
        newer.write("{\"version\":3}");newer.close();
        State s;s.status=Status::Started;
        CHECK(!s.write(local)&&!State::read(local).checkOnLaunch());
        CHECK(newer.open(QIODevice::ReadOnly)&&newer.readAll()=="{\"version\":3}");
    }
    std::puts("Text-only Studio setup, six finishes, update approval, transfers and legacy resume passed");
    return 0;
}
}
