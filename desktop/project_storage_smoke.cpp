// SPDX-License-Identifier: GPL-3.0-only
// Real Save / Save As / Settings, with disposable profiles and no hardware.
#include "window.hpp"
#include "project_files.hpp"
#include "../project_assets.hpp"
#include "project_folders.hpp"
#include "smoke_input.hpp"
#include "../src/devices/codec.hpp"
#include "../src/devices/factory_bank.hpp"
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <filesystem>

namespace ui {
namespace {
using workflow::pump;
QByteArray read(const QString& path){
    QFile file(path);
    return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray{};
}
template<class F> bool refused(F fn){
    try{fn();}catch(const std::exception&){return true;}
    return false;
}
bool waitForBackup(Window& window){
    QElapsedTimer timer;timer.start();
    while(window.projectBackupBusy && timer.elapsed()<10000)
        QApplication::processEvents(QEventLoop::AllEvents,20);
    return !window.projectBackupBusy && window.lastBackup && *window.lastBackup==window.song;
}
bool settings(Window& w,bool backup,bool collect,const QString& screenshot){
    bool clicked=false;
    QObject lifetime;
    QTimer::singleShot(0,&lifetime,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* b=d->findChild<QCheckBox*>("projectBackup");
        auto* c=d->findChild<QCheckBox*>("projectCollect");
        auto* controls=d->findChild<QDialogButtonBox*>();
        if(!b || !c || !controls){d->reject();return;}
        if(b->isChecked()!=backup)b->click();
        if(c->isChecked()!=collect)c->click();
        pump();
        clicked=b->isVisible() && c->isVisible() && d->grab().save(screenshot);
        controls->button(QDialogButtonBox::Ok)->click();
    });
    w.signature(0);pump();
    return clicked && w.song.storage.backup==backup && w.song.storage.collect==collect;
}
bool firstSave(Window& w,const QString& parent,const QString& name,const QString& screenshot,
               bool remember,bool collect){
    bool clicked=false;
    QObject lifetime;
    QTimer::singleShot(0,&lifetime,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* n=d->findChild<QLineEdit*>("projectName");
        auto* p=d->findChild<QLineEdit*>("projectParent");
        auto* b=d->findChild<QCheckBox*>("projectBackup");
        auto* c=d->findChild<QCheckBox*>("projectCollect");
        auto* create=d->findChild<QPushButton*>("saveProjectFolder");
        if(!n || !p || !b || !c || !create ||
           (remember && QDir::fromNativeSeparators(p->text())!=parent)){d->reject();return;}
        n->setText(name);p->setText(QDir::toNativeSeparators(parent));
        if(!b->isChecked())b->click();
        if(c->isChecked()!=collect)c->click();
        pump();
        clicked=create->isEnabled() && d->grab().save(screenshot);
        create->click();
        if(d->isVisible())d->reject();
    });
    const auto ok=w.save();pump();
    return ok && clicked && w.file==QDir(parent).filePath(name+"/"+name+".ayaori");
}
}
int projectStorageSmoke(const QString& dir)try{
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto parent=tmp.filePath("Projects");
    const auto profile=tmp.filePath("author.json");
    CHECK(QDir().mkdir(parent));
    for(auto invalid:{"","..","CON","com2.wav","../bad","bad/foo","NUL","Test.ayaori","tail.","a:b","a?b"})
        CHECK(!project::destinationError(parent,invalid).isEmpty());
    const auto wav=tmp.filePath("Original.wav");
    auto plan=std::make_unique<Plan>(compile(demo(),Rate));plan->frames=Rate/4;
    writeWav(*plan,pathOf(wav));
    const auto raw=read(wav);CHECK(!raw.isEmpty());
    auto owner=std::make_unique<Window>(true,profile,tmp.path());
    auto& w=*owner;w.resize(1440,900);w.show();w.activateWindow();pump();
    auto song=std::make_unique<Song>(Song::blank());CHECK(song->activate(0));
    song->tracks[0].sample={readSourceWav(pathOf(wav)),60,25,Rate/4-56,AudioRegion{}};
    CHECK(song->valid());w.load(*song);pump();
    const QString name="Сессия 夜";
    CHECK(firstSave(w,parent,name,dir+"/save.png",false,true));
    const auto file=w.file;
    const auto copy=QFileInfo(file).dir().filePath("Audio/"+QString::fromStdString(
        song->tracks[0].sample.data->source.sha256)+".wav");
    const auto initial=read(file);CHECK(!initial.isEmpty() && !initial.contains(tmp.path().toUtf8()));
    CHECK(w.prefs.projectParent==parent && read(copy)==raw && w.saved==w.song);
    CHECK(w.projectTimer.isActive() && w.projectTimer.interval()==30*60*1000);
    CHECK(!w.saveProjectFolder(parent,name,true,true) && read(file)==initial);
    const auto backupRoot=QFileInfo(file).dir().filePath("Backups");
    auto versions=[&]{return QDir(backupRoot).entryList(QDir::Dirs|QDir::NoDotAndDotDot,QDir::Name);};
    w.backupProject();CHECK(!w.projectBackupBusy && versions().isEmpty());
    for(const int bpm:{139,151}){
        w.edit([&]{w.song.bpm=bpm;});
        w.backupProject();CHECK(waitForBackup(w));
        CHECK(w.saved!=w.song && w.file==file && read(file)==initial);
        const auto count=versions().size();
        w.backupProject();CHECK(!w.projectBackupBusy && versions().size()==count);
    }
    const auto backups=versions();CHECK(backups.size()==2);
    QSet<int> tempos;
    for(const auto& leaf:backups){
        const auto backup=QDir(backupRoot).filePath(leaf+"/"+name+".ayaori");
        auto restored=std::make_unique<Song>(readSong(pathOf(backup)));
        CHECK(restored->tracks[0].sample.data && !restored->tracks[0].sample.data->source.missing);
        tempos.insert(restored->bpm);
    }
    CHECK(tempos.contains(139) && tempos.contains(151));
    CHECK(settings(w,false,false,dir+"/settings.png"));
    CHECK(!w.projectTimer.isActive() && w.save() && w.file==file && read(copy)==raw);
    auto loaded=std::make_unique<Song>(readSong(pathOf(file)));
    CHECK(!loaded->storage.backup && !loaded->storage.collect);
    CHECK(w.saveProjectFolder(parent,"Variation",true,false));
    CHECK(w.file!=file && w.song.storage.id!=loaded->storage.id);
    CHECK(read(QFileInfo(w.file).dir().filePath("Audio/"+QFileInfo(copy).fileName()))==raw);
    const auto id=w.song.storage.id;
    w.undo();CHECK(w.song.storage.id==id && w.song.storage.folder);
    w.newProject();pump();owner.reset();pump();
    auto reopened=std::make_unique<Window>(true,profile,tmp.path());
    auto& r=*reopened;r.resize(900,600);r.prefs.touch=true;r.applyDensity();r.show();pump();
    r.load(*song);pump();
    CHECK(firstSave(r,parent,"Linked",dir+"/save-touch.png",true,false));
    const auto linked=r.file;
    CHECK(!QFileInfo::exists(QFileInfo(linked).dir().filePath("Audio")) && !read(linked).contains(tmp.path().toUtf8()));
    r.newProject();r.openFile(linked);pump();
    CHECK(r.song.tracks[0].sample.data && !r.song.tracks[0].sample.data->source.missing);
    CHECK(r.projectTimer.isActive());
    auto guest=std::make_unique<Window>(true,tmp.filePath("guest.json"),tmp.path());
    guest->openFile(linked);pump();
    CHECK(guest->song.tracks[0].sample.data && guest->song.tracks[0].sample.data->source.missing);
    CHECK(!guest->projectTimer.isActive());
    CHECK(guest->relinkAudio(guest->song.tracks[0].sample.data,wav));
    CHECK(guest->save() && guest->projectTimer.isActive() && read(wav)==raw);
    CHECK(settings(*guest,true,true,dir+"/collect.png") && guest->save());
    CHECK(read(QFileInfo(linked).dir().filePath("Audio/"+QFileInfo(copy).fileName()))==raw);
    CHECK(read(wav)==raw);
    // A clip is only a placement. Removal, a browser delete and Undo have
    // different storage consequences. Only an unreferenced private copy moves.
    const auto project=QFileInfo(linked).dir();
    const auto asset=project.filePath("Audio/"+QFileInfo(copy).fileName());
    const auto recovery=project.filePath("Recovery/"+QFileInfo(copy).fileName());
    const auto take=guest->song.tracks[0].sample.data;
    CHECK(settings(*guest,true,false,dir+"/retain.png") && guest->save());
    CHECK(guest->linkedProjectFiles.isEmpty() && !guest->song.storage.collect);
    bool changed=false;
    guest->edit([&]{changed=assets::detachAudio(guest->song,0,0);});
    CHECK(changed && guest->song.retainedAudio.size()==1 && guest->save());
    CHECK(read(asset)==raw && !QFileInfo::exists(recovery));
    guest->edit([&]{changed=assets::deleteAudio(guest->song,take);});
    CHECK(changed && guest->song.retainedAudio.empty() && guest->save());
    CHECK(!QFileInfo::exists(asset) && read(recovery)==raw && read(wav)==raw);
    CHECK(QFile::remove(wav)); // private fixture only; no external fallback for Undo
    guest->undo();CHECK(guest->song.retainedAudio.size()==1 && guest->save());
    CHECK(read(asset)==raw && read(recovery)==raw && guest->linkedProjectFiles.isEmpty());
    guest->newProject();guest->openFile(linked);pump();
    CHECK(guest->song.retainedAudio.size()==1 && !guest->song.retainedAudio.front().data->source.missing);
    for(const auto& leaf:backups){
        const auto snapshot=QDir(backupRoot).filePath(leaf+"/"+name+".ayaori");
        CHECK(read(QFileInfo(snapshot).dir().filePath("Audio/"+QFileInfo(copy).fileName()))==raw);
    }
    // A modified legacy Kinu patch must also be self-contained. No absolute
    // paths, no global preset folder, including when Copy is disabled.
    auto legacy=std::make_unique<Song>(Song::blank());CHECK(legacy->activate(0));
    auto& inst=legacy->rack.instruments[0];
    inst.enabled=true;inst.kinu=devices::KinuPresets.back().patch;
    inst.kinu->attack=13;inst.kinu->release=730;
    CHECK(legacy->valid());
    guest->load(*legacy);CHECK(guest->saveProjectFolder(parent,"Legacy",false,false));
    const auto patches=QDir(parent+"/Legacy/Presets");
    const auto names=patches.entryList({"Kinu-*.kinu"},QDir::Files|QDir::NoSymLinks);
    CHECK(names.size()==1);
    const auto data=read(patches.filePath(names.front()));
    CHECK(data.toStdString()==devices::encodePatch(inst) && !data.contains(tmp.path().toUtf8()));
    CHECK(devices::decodePatch(data.toStdString())==inst);
    // One writer's registry cannot be imported by another. Substituting
    // an unrelated project while its timer is armed must not create Backups.
    CHECK(guest->saveProjectFolder(parent,"Timer",true,true));
    const auto snap=project::snapshot(*guest,std::make_shared<const Song>(guest->song));
    const auto timerHome=QFileInfo(snap.from).dir();
    const auto old=timerHome.filePath("safe.old");
    auto other=snap;other.settings=profile;
    CHECK(refused([&]{project::backup(other);}));
    CHECK(QFile::rename(snap.from,old) && QFile::copy(file,snap.from));
    CHECK(refused([&]{project::backup(snap);}) && !timerHome.exists("Backups"));
    CHECK(refused([&]{project::write(snap,snap.from,false);}) && read(snap.from)==read(file));
    CHECK(QFile::remove(snap.from) && QFile::rename(old,snap.from));
    auto occupied=QDir(timerHome.filePath("Presets"));
    const auto item=occupied.filePath(names.front());
    CHECK(read(item)==data);
    // Never overwrite an edited gathered copy or the last saved document.
    const auto previous=read(snap.from);
    QFile edited(item);CHECK(edited.open(QIODevice::WriteOnly) && edited.write("edited")==6);edited.close();
    CHECK(refused([&]{project::write(snap,snap.from,false);}));
    CHECK(read(snap.from)==previous && read(item)=="edited");
    auto blank=std::make_shared<Song>(Song::blank());blank->storage=snap.content->storage;
    auto dropped=snap;dropped.content=blank;
    CHECK(!project::write(dropped,snap.from,false).file.isEmpty() && read(item)=="edited");
    // Previously existing files, other manifests and shared hard links
    // must not be interpreted as private files we can move to Recovery.
    auto checkShared=[&](const QString& title,bool neighbour,bool hardLink){
        if(!guest->saveProjectFolder(parent,title,true,true))return false;
        const auto base=QFileInfo(guest->file).dir();
        const auto path=base.filePath("Presets/"+names.front());
        if(neighbour && !QFile::copy(guest->file,base.filePath("Other.ayaori")))return false;
        if(hardLink)std::filesystem::create_hard_link(pathOf(path),pathOf(base.filePath("user.kinu")));
        auto empty=std::make_shared<Song>(Song::blank());empty->storage=guest->song.storage;
        auto changed=project::snapshot(*guest,empty);
        if(!neighbour && !hardLink)changed.settings=profile;
        project::write(changed,guest->file,false);
        return read(path)==data && !base.exists("Recovery");
    };
    CHECK(checkShared("Shared",true,false));
    CHECK(checkShared("Foreign",false,false));
#ifndef Q_OS_WIN
    CHECK(checkShared("MultiLink",false,true));
    const auto blocked=project::snapshot(*guest,std::make_shared<const Song>(guest->song));
    const auto privateDir=tmp.filePath("not-a-backup");
    CHECK(QDir().mkdir(privateDir));
    std::filesystem::create_directory_symlink(pathOf(privateDir),pathOf(QFileInfo(blocked.from).dir().filePath("Backups")));
    CHECK(refused([&]{project::backup(blocked);}) && QDir(privateDir).isEmpty());
#endif
    std::puts("Ownership: substituted project, foreign profile, edited asset, neighbouring file, unsafe backup destinations passed");
    std::puts("Managed assets: arrangement detach, browser delete, Recovery, Undo without originals, independent backups and custom embedded Kinu passed");
    std::puts("Project folders: first save, persistent parent, options, timer, two backups, Save As, Undo, linked and collected WAV, isolated profiles passed");
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"Project storage: %s\n",e.what());return 1;}
}
