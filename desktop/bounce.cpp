// SPDX-License-Identifier: GPL-3.0-only
#include "bounce.hpp"
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QTemporaryDir>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#include <cstdio>
#endif

namespace ui::bounce {
using namespace ayaori;
namespace {
[[noreturn]] void fail(const QString& path,const QString& message){
    throw std::runtime_error((QDir::toNativeSeparators(path)+": "+message).toStdString());
}
Stamp statFile(const QString& path){
    QFileInfo file(path);
    if(file.isSymLink() || (file.exists() && !file.isFile()))fail(path,"Choose a regular file.");
    if(!file.exists())return {};
    Stamp result{true,file.size(),file.lastModified().toMSecsSinceEpoch(),file.birthTime().toMSecsSinceEpoch()};
#ifdef Q_OS_WIN
    auto handle=CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()),FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
    if(handle==INVALID_HANDLE_VALUE)fail(path,"Cannot inspect this output.");
    BY_HANDLE_FILE_INFORMATION info{};
    auto ok=GetFileInformationByHandle(handle,&info);CloseHandle(handle);
    if(!ok || (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))fail(path,"Cannot verify this output.");
    result.device=info.dwVolumeSerialNumber;
    result.inode=(quint64(info.nFileIndexHigh)<<32)|info.nFileIndexLow;
    result.modified=qint64((quint64(info.ftLastWriteTime.dwHighDateTime)<<32)|info.ftLastWriteTime.dwLowDateTime);
#else
    struct stat status{};
    if(lstat(QFile::encodeName(path).constData(),&status) || !S_ISREG(status.st_mode))
        fail(path,"Cannot verify this output.");
    result.device=quint64(status.st_dev);result.inode=quint64(status.st_ino);
#ifdef Q_OS_LINUX
    result.modified=status.st_mtim.tv_sec*1000000000LL+status.st_mtim.tv_nsec;
#endif
#endif
    return result;
}
bool moveNew(const QString& from,const QString& to){
#ifdef Q_OS_WIN
    return MoveFileExW(reinterpret_cast<LPCWSTR>(from.utf16()),reinterpret_cast<LPCWSTR>(to.utf16()),
                       MOVEFILE_WRITE_THROUGH);
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID) && defined(RENAME_NOREPLACE)
    return ::renameat2(AT_FDCWD,QFile::encodeName(from).constData(),AT_FDCWD,
                       QFile::encodeName(to).constData(),RENAME_NOREPLACE)==0;
#else
    if(QFileInfo(to).isSymLink() || QFileInfo::exists(to))return false;
    return QFileInfo(from).isDir()?QDir().rename(from,to):QFile::rename(from,to);
#endif
}
void newFolder(const QString& dir){
    QFileInfo info(dir);
    if(info.exists() || info.isSymLink())fail(dir,"Choose a new stems folder. Existing folders are never merged.");
}
void check(const Target& file){
    if(statFile(file.file)!=file.prior)fail(file.file,"Output changed. Confirm the destination again.");
}
void publish(const Batch& batch,const QStringList& temporary,QTemporaryDir& staging){
    if(!batch.folder.isEmpty()){
        newFolder(batch.folder);
        if(!moveNew(staging.filePath("stems"),batch.folder))fail(batch.folder,"Cannot publish stems.");
        return;
    }
    for(const auto& item:batch.files)check(item);
    // All encoders have finished and closed. Keep displaced files in the
    // sibling staging directory until the last move succeeds. Never merge
    // or silently replace a new arrival during final publication.
    struct Change {QString path,back;Stamp installed;bool moved=false;};
    std::vector<Change> changes;
    changes.reserve(batch.files.size());
    try{
        for(qsizetype i=0;i<batch.files.size();++i){
            const auto& file=batch.files[i];
            changes.push_back({file.file,{},statFile(temporary[i])});
            auto& change=changes.back();
            if(file.prior.exists){
                auto backup=staging.filePath("original-"+QString::number(i));
                if(!moveNew(file.file,backup))fail(file.file,"Cannot move the previous file.");
                change.back=backup;
                if(statFile(backup)!=file.prior)fail(file.file,"The previous file changed during export.");
            }
            if(!moveNew(temporary[i],file.file))fail(file.file,"Cannot publish this output.");
            change.moved=true;
        }
    }catch(...){
        bool restored=true;
        for(auto it=changes.rbegin();it!=changes.rend();++it){
            try{
                if(it->moved && (statFile(it->path)!=it->installed || !QFile::remove(it->path)))restored=false;
                if(!it->back.isEmpty() && !moveNew(it->back,it->path))restored=false;
            }catch(...){restored=false;}
        }
        if(!restored){
            staging.setAutoRemove(false);
            fail(staging.path(),"Destination changed during rollback. Recovery files kept here.");
        }
        throw;
    }
}
}
QString outputPath(QString requested,QString extension){
    if(requested.endsWith(extension,Qt::CaseInsensitive))return requested;
    const auto suffix=QFileInfo(requested).suffix().toLower();
    if(suffix=="wav" || suffix=="flac" || suffix=="mp3" || suffix=="opus" || suffix=="ogg" ||
       suffix=="mid" || suffix=="midi")requested.chop(suffix.size()+1);
    return requested+extension;
}
QStringList Batch::collisions() const{
    QStringList result;
    for(const auto& f:files)if(f.prior.exists)result.append(f.file);
    return result;
}
Batch prepare(const Song& song,QString path,const ExportSpec& opts,const Formats& f){
    const bool midi=opts.encoding==Encoding::Midi1;
    const auto parent=QFileInfo(path).dir();
    if(!QDir::isAbsolutePath(path) || !parent.exists() || QFileInfo(path).fileName().isEmpty() ||
       QFileInfo(path).fileName()=="." || QFileInfo(path).fileName()=="..")
        fail(path,"Choose a destination inside an existing folder.");
    Batch result{opts,f,{},{}};
    if(midi){
        if(opts.source==Bus::Stems)fail(path,"MIDI is one Type 1 file.");
        auto file=outputPath(path,".mid");
        result.files.push_back({file,int(opts.source),Wave,statFile(file)});
        return result;
    }
    if(!f.valid())fail(path,"Enable an audio format and check its settings.");
    auto add=[&](QString base,int track){
        for(int i=0;i<FormatCount;++i)if(f.enabled[i]){
            const auto file=result.folder.isEmpty()?outputPath(base,extensions[i]):base+extensions[i];
            result.files.push_back({file,track,Format(i),statFile(file)});
        }
    };
    if(opts.source==Bus::Stems){
        newFolder(path);result.folder=path;
        for(int t=0;t<MaxTracks;++t)if(song.tracks[t].active)
            add(QDir(path).filePath(QString::fromStdString(stemLabel(song,t))),t);
    }else add(path,int(opts.source));
    if(result.files.empty())fail(path,"There are no tracks to export.");
    return result;
}
void render(const Batch& batch,const Song& song,ExportMonitor* monitor,const ExternalAudio& external,
            const ExternalAudio& wet,const AyAudio& ay,const devices::ExternalEffectFactory& effects){
    if(batch.files.isEmpty())throw std::invalid_argument("No outputs");
    const auto path=batch.folder.isEmpty()?batch.files.first().file:batch.folder;
    if(monitor)monitor->report(0);
    if(!batch.folder.isEmpty())newFolder(batch.folder);
    for(const auto& f:batch.files)check(f);
    QTemporaryDir stage(QFileInfo(path).dir().filePath(".ayaori-export-XXXXXX"));
    if(!stage.isValid())fail(path,"Cannot create a temporary file in this folder.");
    if(!batch.folder.isEmpty() && !QDir(stage.path()).mkdir("stems"))fail(path,"Cannot prepare stems.");
    QStringList temporary;
    for(const auto& f:batch.files)temporary<<stage.filePath(batch.folder.isEmpty()?
        "part-"+QString::number(temporary.size()):"stems/"+QFileInfo(f.file).fileName());
    auto perFile=[&](qsizetype i,auto action){
        try{action();}
        catch(const ExportCancelled&){throw;}
        catch(const std::exception& e){fail(batch.files[i].file,QString::fromUtf8(e.what()));}
    };
    const auto& opts=batch.spec;
    if(opts.encoding==Encoding::Midi1){
        perFile(0,[&]{
            exportSong(song,QFileInfo(temporary.first()).filesystemFilePath(),opts,monitor);
        });
    }else{
        const int end=opts.end?opts.end:song.endTick();
        const auto clock=timeline(song,opts.rate,end);
        const int count=clock.frame(end)-clock.frame(opts.first);
        const Tags tags(batch.formats.includeTags?&song.info:nullptr);
        std::vector<std::unique_ptr<Writer>> writers;
        std::array<std::vector<qsizetype>,MaxTracks+1> byBus;
        for(qsizetype i=0;i<batch.files.size();++i)perFile(i,[&]{
            const auto& f=batch.files[i];
            writers.emplace_back(openWriter(f.format,temporary[i],codecRoot(),opts,batch.formats,count,tags));
            byBus.at(size_t(f.bus+1)).push_back(i);
        });
        streamExport(song,opts,[&](int bus,std::span<const float> pcm){
            for(auto i:byBus.at(size_t(bus+1)))perFile(i,[&]{writers[i]->push(pcm);});
        },monitor,external,wet,ay,effects);
        for(qsizetype i=0;i<batch.files.size();++i)perFile(i,[&]{writers[i]->finish();});
    }
    if(monitor)monitor->report(999);
    publish(batch,temporary,stage);
    if(monitor)monitor->permille.store(1000);
}
}
