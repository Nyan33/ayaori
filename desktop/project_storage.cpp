// SPDX-License-Identifier: GPL-3.0-only
#include "project_files.hpp"
#include "project_folders.hpp"
#include "ay_host.hpp"
#include "window.hpp"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProgressDialog>
#include <QScopedValueRollback>
#include <QUuid>
#include <QtConcurrentRun>

namespace ui {
namespace {
struct Result { project::Published saved;QString problem; };
Result publish(const project::Snapshot& snapshot,const QString& path,bool fresh)try{
    return {project::write(snapshot,path,fresh),{}};
}catch(const std::exception& e){return {{},QString::fromUtf8(e.what())};}
bool saveCurrent(Window& w,const QString& path,ProjectStorage options,bool fresh){
    auto version=std::make_shared<Song>(w.song);version->storage=std::move(options);
    auto request=project::snapshot(w,version);
    const auto epoch=w.projectEpoch;
    QFutureWatcher<Result> task;
    QEventLoop loop;
    QObject::connect(&task,&QFutureWatcher<Result>::finished,&loop,&QEventLoop::quit);
    task.setFuture(QtConcurrent::run([request,path,fresh]{return publish(request,path,fresh);}));
    if(!task.isFinished()){
        QProgressDialog wait("Saving project…",QString{},0,0,&w);
        wait.setWindowModality(Qt::ApplicationModal);wait.setCancelButton(nullptr);
        wait.setMinimumDuration(180);
        QTimer::singleShot(180,&wait,[&]{if(!task.isFinished())wait.show();});
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    }
    const auto result=task.result();
    if(epoch!=w.projectEpoch)return false;
    if(!result.problem.isEmpty()){
        if(fresh)w.status->setText(result.problem);else w.error(result.problem);
        return false;
    }
    ++w.projectEpoch;w.lastBackup.reset();w.projectBackupBusy=false;
    w.projectTimer.stop();
    w.file=result.saved.file;w.song.storage=version->storage;w.saved=*version;
    w.linkedProjectFiles=result.saved.links;
    w.setProperty("localProjectSave",true);
    w.sync();
    w.status->setText(result.saved.warning.isEmpty()?"Saved "+QFileInfo(w.file).fileName():result.saved.warning);
    return true;
}
}
bool Window::saveProjectFolder(const QString& parent,const QString& name,bool backup,bool collect){
    const auto issue=project::destinationError(parent,name);
    if(!issue.isEmpty()){status->setText(issue);return false;}
    const auto path=QDir(parent).filePath(name+"/"+name+".ayaori");
    ProjectStorage options{true,backup,collect,QUuid::createUuid().toString(QUuid::Id128).toStdString()};
    if(!saveCurrent(*this,path,options,true))return false;
    prefs.projectParent=QFileInfo(parent).absoluteFilePath();
    if(!settingsPath.isEmpty() && !writePreferences(settingsPath,prefs))
        status->setText("Project saved. Preferences are read-only; the next location could not be remembered.");
    return true;
}
bool Window::saveAs(const QString& path){
    if(song.storage.folder)return saveCurrent(*this,path,song.storage,false);
    // Keep an explicit legacy path for existing loose documents and tools.
    try{if(!ay->saveBanks(path))return false;saveSong(song,pathOf(path));}
    catch(const std::exception& e){error(QString::fromUtf8(e.what()));return false;}
    file=path;saved=song;sync();status->setText("Saved "+QFileInfo(file).fileName());return true;
}
void Window::loadProjectStorage(){
    ++projectEpoch;projectTimer.stop();projectBackupBusy=false;lastBackup.reset();
    setProperty("localProjectSave",false);
    linkedProjectFiles.clear();missingProjectBanks.clear();
    if(file.isEmpty())return;
    try{
        const bool trusted=project::resolve(song,file,settingsPath,linkedProjectFiles,missingProjectBanks);
        setProperty("localProjectSave",trusted);
        saved=song;
    }catch(const std::exception& e){status->setText(QString::fromUtf8(e.what()));}
}
void Window::syncProjectBackup(){
    // A project received from someone else cannot authorize background
    // writes. Manual Save registers it at its current local destination.
    const auto& prefs=song.storage;
    const bool run=!file.isEmpty() && prefs.folder && prefs.backup && property("localProjectSave").toBool();
    if(!run)projectTimer.stop();
    else if(!projectTimer.isActive())projectTimer.start();
}
void Window::backupProject(){
    if(projectBackupBusy || !projectTimer.isActive() || file.isEmpty() ||
       !song.storage.backup || !song.storage.folder || song==saved || (lastBackup && *lastBackup==song))return;
    if(QApplication::mouseButtons()!=Qt::NoButton || roll->drag || arrange->audioDrag){
        const auto epoch=projectEpoch;
        QTimer::singleShot(3000,this,[this,epoch]{if(epoch==projectEpoch)backupProject();});
        return;
    }
    const auto epoch=projectEpoch;
    auto content=std::make_shared<const Song>(song);
    auto request=project::snapshot(*this,content);
    projectBackupBusy=true;
    auto task=new QFutureWatcher<QString>(this);
    connect(task,&QFutureWatcher<QString>::finished,this,[this,task,epoch,content]{
        const auto problem=task->result();task->deleteLater();
        if(epoch!=projectEpoch)return;
        projectBackupBusy=false;
        if(!problem.isEmpty())status->setText("Backup failed: "+problem);
        else lastBackup=content; // never change the active file or clear the dirty indicator
    });
    task->setFuture(QtConcurrent::run([request]()->QString{
        try{project::backup(request);return {};}
        catch(const std::exception& e){return QString::fromUtf8(e.what());}
    }));
}
bool Window::missingBank(int t) const{
    if(t<0 || t>=MaxTracks)return false;
    const auto& bind=song.tracks[t].ay.binding;
    return bind && !bind->bankSha.empty() && !ay->bank(t) &&
           missingProjectBanks.contains(QString::fromStdString(bind->bankSha));
}
bool Window::missingSoundFont(int t) const{
    return t>=0 && t<MaxTracks && song.rack.instruments[t].font && song.rack.instruments[t].font->missing();
}
bool Window::relinkAudio(const SamplePtr& item,const QString& path)try{
    if(!item || path.isEmpty() || !item->source.missing)return false;
    const auto prior=item;
    if(!storage::approvedFile(pathOf(path),false))throw std::runtime_error("Choose a local WAV without symbolic links.");
    auto take=std::const_pointer_cast<Sample>(readSourceWav(pathOf(path)));
    if(take->source.sha256!=prior->source.sha256 || take->channels!=prior->channels ||
       take->rate!=prior->rate || take->frames()!=prior->frames())
        throw std::runtime_error("This WAV does not match the missing recording. Choose the original file.");
    take->source.identity=prior->source.identity;
    take->source.label=QFileInfo(path).fileName().toStdString();
    auto before=std::make_unique<Song>(song);
    storage::recordings(song,[&](SamplePtr& ptr){
        if(ptr==prior || (ptr->source.missing && ptr->source.sha256==prior->source.sha256 &&
                          ptr->source.identity==prior->source.identity))ptr=take;
    });
    if(!commit(*before))return false;
    status->setText("Relinked "+QFileInfo(path).fileName());return true;
}catch(const std::exception& e){error(QString::fromUtf8(e.what()));return false;}
bool Window::relinkSoundFont(int t,const QString& path)try{
    if(!missingSoundFont(t) || path.isEmpty())return false;
    if(!storage::approvedFile(pathOf(path),true))throw std::runtime_error("Choose a local SF2 without symbolic links.");
    auto replacement=devices::SoundFont::load(pathOf(path));
    if(song.rack.instruments[t].font->digest()!=replacement->digest())
        throw std::runtime_error("This SoundFont does not match the saved bank.");
    auto before=std::make_unique<Song>(song);
    for(auto& inst:song.rack.instruments)if(inst.font && inst.font->missing() &&
          inst.font->digest()==replacement->digest() && replacement->find(inst.bank,inst.program))inst.font=replacement;
    if(!commit(*before))return false;
    status->setText("Relinked "+QFileInfo(path).fileName());return true;
}catch(const std::exception& e){error(QString::fromUtf8(e.what()));return false;}
}
