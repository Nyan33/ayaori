// SPDX-License-Identifier: GPL-3.0-only
#include "project_files.hpp"
#include "ay_host.hpp"
#include "aypreset.hpp"
#include "../src/devices/codec.hpp"
#include "window.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUuid>
#include <mutex>
#include <set>

namespace ui::project {
using namespace ayaori;
namespace fs=std::filesystem;
namespace {
constexpr int registryLimit=2*1024*1024;
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
QString text(std::string_view value){return QString::fromUtf8(value.data(),qsizetype(value.size()));}
QString nativePath(const fs::path& value){
    auto u=value.generic_u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(u.data()),qsizetype(u.size()));
}
QString wavKey(const Sample::Source& s){return "W:"+text(s.identity)+":"+text(s.sha256);}
QString fontKey(const std::string& id){return "S:"+text(id);}
struct Registry {
    Links links;
    QSet<QString> owned;
    bool valid=false;
};
// External paths and write ownership belong only to the local user who
// picked them. Neither a copied document nor its UUID grants permission.
QString registryPath(const QString& settings,const QString& file,const ProjectStorage& data){
    if(settings.isEmpty() || file.isEmpty() || !data.folder || !data.valid())return {};
    const auto key=QFileInfo(file).absoluteFilePath().toUtf8()+'\0'+QByteArray::fromStdString(data.id);
    const auto token=QCryptographicHash::hash(key,QCryptographicHash::Sha256).toHex();
    return QFileInfo(settings).absoluteFilePath()+".projects/"+QString::fromLatin1(token)+".json";
}
Registry readRegistry(const QString& path){
    Registry result;
    QFileInfo info(path);
    if(path.isEmpty() || !info.isFile() || info.isSymbolicLink() || info.isJunction() ||
       !storage::checkedRoot(pathOf(info.absolutePath())) || info.size()>registryLimit)return result;
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))return result;
    const auto obj=QJsonDocument::fromJson(file.read(registryLimit)).object();
    if(obj.value("version").toInt()!=1 || obj.value("key").toString()!=info.completeBaseName())return result;
    const auto refs=obj.value("links").toObject();
    for(auto i=refs.begin();i!=refs.end();++i){
        auto value=i.value().toString();
        if(value.size()<=4096 && QDir::isAbsolutePath(value))result.links.insert(i.key(),value);
    }
    for(const auto& item:obj.value("owned").toArray())result.owned.insert(item.toString());
    result.valid=true;return result;
}
bool writeRegistry(const QString& path,const Registry& data){
    if(path.isEmpty())return false;
    QFileInfo file(path);
    if(file.isSymbolicLink() || file.isJunction() || (file.exists() && !readRegistry(path).valid))return false;
    const auto parent=file.absolutePath();
    if(!QFileInfo::exists(parent)){
        const auto info=QFileInfo(parent);
        if(!storage::checkedRoot(pathOf(info.absolutePath())) || info.isSymbolicLink() ||
           info.isJunction() || !QDir().mkdir(parent))return false;
    }
    if(!storage::checkedRoot(pathOf(parent)))return false;
    QJsonObject refs;
    for(auto i=data.links.begin();i!=data.links.end();++i)refs.insert(i.key(),i.value());
    QJsonArray owned;
    for(auto& id:data.owned)owned.append(id);
    const auto bytes=QJsonDocument(QJsonObject{{"version",1},{"key",file.completeBaseName()},
                                              {"links",refs},{"owned",owned}}).toJson(QJsonDocument::Compact);
    QSaveFile out(path);out.setDirectWriteFallback(false);
    return bytes.size()<=registryLimit && out.open(QIODevice::WriteOnly) &&
           out.write(bytes)==bytes.size() && out.commit();
}
QString mediaFile(const QString& project,const QString& key){
    if(project.isEmpty() || key.size()!=65 || !VstBinding::hex(key.mid(1).toStdString(),64))return {};
    const auto id=key.mid(1);
    if(key[0]=='A')return project+".media/media/"+id+".bin";
    const auto presets=QFileInfo(project).dir().filePath("Presets/");
    if(key[0]=='K')return presets+"Kinu-"+id+".aypreset";
    if(key[0]=='N')return presets+"NoRef-"+id+".aypreset";
    if(key[0]=='E')return presets+"Kinu-"+id+".kinu";
    if(key[0]!='S' && key[0]!='W')return {};
    return nativePath(storage::localFile(pathOf(project),id.toStdString(),key[0]=='S'));
}
bool regular(const QString& path){
    const QFileInfo f(path);
    return !path.isEmpty() && f.isFile() && !f.isSymbolicLink() && !f.isJunction() &&
        f.absoluteFilePath()==f.canonicalFilePath() && storage::checkedRoot(pathOf(f.absolutePath()));
}
bool verified(const QString& file,const QString& key)try{
    if(!regular(file))return false;
    const auto id=key.mid(1).toStdString();
    if(key.front()=='W')return readSourceWav(pathOf(file))->source.sha256==id;
    if(key.front()=='K'||key.front()=='N'||key.front()=='E'){
        const auto limit=key.front()=='E'?devices::MaxPatchBytes:preset::max_bytes;
        return sdk::Bank::read(pathOf(file),limit)->key()==id;
    }
    return sdk::Bank::read(pathOf(file))->key()==id;
}catch(...){return false;}
void recover(const QString& project,const QString& key){
    const auto path=mediaFile(project,key);
    if(path.isEmpty() || !verified(path,key) || fs::hard_link_count(pathOf(path))!=1)return;
    const auto dir=QFileInfo(project).dir();
    // Never infer that a neighbouring manifest is independent.
    if(dir.entryList({"*.ayaori"},QDir::Files|QDir::Hidden).size()!=1)return;
    const auto recovery=dir.filePath("Recovery");
    if(!QFileInfo::exists(recovery))dir.mkdir("Recovery");
    if(!storage::checkedRoot(pathOf(recovery)))return;
    auto to=QDir(recovery).filePath(QFileInfo(path).fileName());
    if(QFileInfo::exists(to))to+="."+QUuid::createUuid().toString(QUuid::Id128);
    // QFile::rename refuses an existing destination. No recursive deletion:
    // edited, linked, shared and unknown files stay exactly where they are.
    if(!QFileInfo(to).isSymbolicLink() && !QFileInfo(to).isJunction())QFile::rename(path,to);
}
// Publish immutable, content-addressed copies without mutating a previously
// saved preset, an adjacent user file, or any of the user's global libraries.
void publishAsset(const QString& target,const QString& key,std::span<const uint8_t> data){
    const auto file=mediaFile(target,key);
    require(!file.isEmpty(),"Invalid project asset name");
    const auto info=QFileInfo(file);
    const auto folder=info.absolutePath();
    const auto parent=QFileInfo(target).dir();
    require(storage::checkedRoot(pathOf(parent.absolutePath())) &&
            (QFileInfo::exists(folder) || parent.mkdir(info.dir().dirName())) &&
            storage::checkedRoot(pathOf(folder)),"Invalid or linked project asset folder");
    if(info.exists() || info.isSymbolicLink() || info.isJunction()){
        require(verified(file,key),"A project asset has changed. Its original has not been overwritten.");
        return;
    }
    QTemporaryFile stage(QDir(folder).filePath(".ayaori-XXXXXX"));
    require(stage.open() &&
            stage.write(reinterpret_cast<const char*>(data.data()),qint64(data.size()))==qint64(data.size()) &&
            stage.flush(),"Failed to write the project asset");
    stage.close();
    require(stage.error()==QFileDevice::NoError && verified(stage.fileName(),key),"Incomplete project asset");
    require(stage.rename(file),"Cannot publish the project asset without replacing another file");
    stage.setAutoRemove(false);
}
struct Plan {
    Links links;
    QSet<QString> required,absent;
};
Plan prepare(const Snapshot& snapshot,const QString& target){
    Plan p;
    const auto& song=*snapshot.content;
    auto active=[&](const QString& key){
        p.required.insert(key);
        auto file=mediaFile(target,key);
        if(!file.isEmpty() && fs::symlink_status(pathOf(file)).type()==fs::file_type::not_found)
            p.absent.insert(key);
    };
    auto patch=[&](QChar type,std::span<const uint8_t> data){
        const auto key=QString(type)+QString::fromLatin1(QCryptographicHash::hash(
            QByteArrayView(reinterpret_cast<const char*>(data.data()),qsizetype(data.size())),
            QCryptographicHash::Sha256).toHex());
        if(p.required.contains(key))return;
        active(key);
        publishAsset(target,key,data);
    };
    auto linked=[&](const QString& key,QString file){
        if(!QDir::isAbsolutePath(file))file=snapshot.approved.value(key);
        if(!file.isEmpty() && QDir::isAbsolutePath(file))p.links.insert(key,file);
    };
    storage::recordings(song,[&](const SamplePtr& item){
        const auto& s=item->source;
        if(s.sha256.empty())return;
        auto key="W"+text(s.sha256);
        active(key);
        if(!song.storage.collect && !s.managed && !regular(mediaFile(snapshot.from,key))){
            const auto prior=QFileInfo(snapshot.from).dir().filePath("Recovery/"+text(s.sha256)+".wav");
            if(snapshot.from.isEmpty() || !verified(prior,key))linked(wavKey(s),text(s.path));
        }
    });
    for(const auto& inst:song.rack.instruments)if(inst.kinu){
        const auto bytes=devices::encodePatch(inst);
        patch('E',{reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size()});
    }
    for(const auto& inst:song.rack.instruments)if(inst.font){
        const auto& id=inst.font->digest();
        const auto key="S"+text(id);
        active(key);
        if(!song.storage.collect && !regular(mediaFile(snapshot.from,key)))
            linked(fontKey(id),nativePath(inst.font->sourcePath()));
    }
    for(const auto& track:song.tracks)if(const auto& binding=track.ay.binding;binding){
        const auto& id=binding->bankSha;
        if(binding->id==native::KinuId || binding->id==native::NoRefId){
            const bool kinu=binding->id==native::KinuId;
            const auto need=id.empty()?preset::Media{}:preset::Media{kinu?"kinu":"nrb",id};
            const auto bytes=preset::encode(binding->id,binding->state,need);
            patch(kinu?'K':'N',bytes);
        }
        if(id.empty())continue;
        const auto key=(binding->id==native::IvoryId?"S":"A")+text(id);
        active(key);
        if(binding->id==native::IvoryId && !song.storage.collect && !regular(mediaFile(snapshot.from,key)))
            linked(ivoryKey(id),snapshot.approved.value(ivoryKey(id)));
    }
    return p;
}
void saveNative(const Snapshot& snapshot,const QString& target,const Links& linked){
    std::set<std::string> seen;
    std::unique_ptr<sdk::MediaStore> store;
    for(const auto& track:snapshot.content->tracks){
        const auto& binding=track.ay.binding;
        if(!binding || binding->bankSha.empty())continue;
        const auto& id=binding->bankSha;
        const bool ivory=binding->id==native::IvoryId;
        if(ivory && linked.contains(ivoryKey(id)))continue;
        const auto key=(ivory?"S":"A")+text(id);
        if(!seen.insert(key.toStdString()).second)continue;
        auto it=snapshot.banks.find(id);
        sdk::BankPtr bytes=it!=snapshot.banks.end()?it->second:nullptr;
        if(!bytes){
            // A missing executable is not a reason to drop known media.
            // Read only digest-pinned data. No plug-in runs during save.
            auto file=mediaFile(snapshot.from,key);
            if(!regular(file) && ivory)file=mediaFile(snapshot.from,"A"+text(id)); // legacy sidecar
            if(!regular(file) && !snapshot.from.isEmpty())
                file=QFileInfo(snapshot.from).dir().filePath("Recovery/"+text(id)+(ivory?".sf2":".bin"));
            if(!regular(file) && binding->id==native::IvoryId){
                file=snapshot.approved.value(ivoryKey(id));
                if(!storage::approvedFile(pathOf(file),true))file.clear();
            }
            if(!regular(file))continue; // keep the unresolved binding
            bytes=sdk::Bank::read(pathOf(file));
        }
        require(bytes && bytes->key()==id,"Project bank fingerprint mismatch");
        if(ivory){
            require(bytes->bytes().size()<=devices::SoundFont::MaxFileBytes,"SoundFont too large");
            publishAsset(target,key,bytes->bytes());
            continue;
        }
        if(!store)store=std::make_unique<sdk::MediaStore>(native::mediaDirectory(target,true));
        store->persist(bytes).get();
    }
}
}
QString ivoryKey(const std::string& id){return "I:"+text(id);}
Snapshot snapshot(const Window& window,std::shared_ptr<const Song> song){
    Snapshot result{std::move(song),window.file,window.settingsPath,window.linkedProjectFiles,{}};
    for(auto& track:result.content->tracks)if(const auto& bind=track.ay.binding;bind&&!bind->bankSha.empty())
        if(auto bytes=window.ay->savedBank(bind->bankSha))result.banks.emplace(bind->bankSha,std::move(bytes));
    return result;
}
bool resolve(Song& song,const QString& file,const QString& settings,Links& links,QSet<QString>& missing){
    links.clear();missing.clear();
    const auto registry=readRegistry(registryPath(settings,file,song.storage));
    links=registry.links;
    if(song.storage.folder && registry.valid){
        storage::Paths locations;
        storage::recordings(song,[&](const SamplePtr& take){
            const auto& s=take->source;
            if(auto location=links.value(wavKey(s));!location.isEmpty())
                locations.emplace_back(s.identity,pathOf(location));
        });
        for(const auto& slot:song.rack.instruments)if(slot.font && slot.font->missing()){
            const auto& id=slot.font->digest();
            if(auto location=links.value(fontKey(id));!location.isEmpty())locations.emplace_back(id,pathOf(location));
        }
        if(!locations.empty())storage::resolve(song,pathOf(file),locations);
        require(song.valid(),"Invalid media assignments in this project");
    }
    for(const auto& track:song.tracks)if(const auto& b=track.ay.binding;b && !b->bankSha.empty()){
        const auto key=text(b->bankSha);
        if(!regular(mediaFile(file,"A"+key)) &&
           !(b->id==native::IvoryId && ((song.storage.folder && regular(mediaFile(file,"S"+key))) ||
                        storage::approvedFile(pathOf(links.value(ivoryKey(b->bankSha))),true))))
            missing.insert(key);
    }
    return registry.valid;
}
native::Media recallBank(const QString& file,const std::string& pin,bool soundFont,
                         bool folder,const QString& approvedLink){
    require(!file.isEmpty() && VstBinding::hex(pin,64),"Invalid project bank reference");
    if(soundFont && folder){
        // Even when upgrading a trusted module, use only this document's
        // exact, approved bank. Never load a bank from a global library.
        const auto collected=mediaFile(file,"S"+text(pin));
        const auto legacy=mediaFile(file,"A"+text(pin));
        auto present=[](const QString& name){
            const QFileInfo f(name);
            return f.exists() || f.isSymbolicLink() || f.isJunction();
        };
        const bool local=present(collected);
        if(local || (!approvedLink.isEmpty() && !present(legacy))){
            const auto& source=local?collected:approvedLink;
            require(storage::approvedFile(pathOf(source),true),"SoundFont is unavailable.");
            auto body=native::readMediaFile(source,true);
            require(body->key()==pin,"SoundFont changed.");
            return native::describeMedia(std::move(body),true);
        }
    }
    return native::recallMedia(file,pin,soundFont);
}
Published write(const Snapshot& request,QString destination,bool fresh){
    static std::mutex guard;
    std::lock_guard lock(guard);
    const auto& song=*request.content;
    require(song.storage.folder && song.storage.valid() && song.valid(),"Invalid project");
    const auto info=QFileInfo(destination);
    destination=info.absoluteFilePath();
    const auto folder=info.absolutePath();
    QString target=destination;
    std::unique_ptr<QTemporaryDir> stage;
    if(fresh){
        const auto parent=QFileInfo(folder).absolutePath();
        require(storage::checkedRoot(pathOf(parent)) && !QFileInfo::exists(folder) &&
                !QFileInfo(folder).isSymbolicLink(),"That project folder already exists or is unavailable");
        stage=std::make_unique<QTemporaryDir>(QDir(parent).filePath(".ayaori-project-XXXXXX"));
        require(stage->isValid(),"Cannot create the project folder");
        target=stage->filePath(info.fileName());
    }else{
        require(storage::checkedRoot(pathOf(folder)) && !info.isSymbolicLink() && !info.isJunction(),
                "Cannot save through a linked file or project folder");
        if(info.exists()){
            require(regular(destination),"Destination is not a regular project file");
            require(readSong(pathOf(destination)).storage.id==song.storage.id,
                    "The project on disk has changed. Use Save As to keep both versions.");
        }
    }
    const auto path=registryPath(request.settings,destination,song.storage);
    auto registry=readRegistry(path);
    auto plan=prepare(request,target);
    // Link locations must be durable before committing the new manifest.
    // Keep old keys too until publication succeeds, to protect the old save.
    if(!plan.links.isEmpty()){
        registry.links.insert(plan.links);
        require(writeRegistry(path,registry),"Cannot remember source locations. Enable Copy or choose writable preferences.");
    }
    saveNative(request,target,plan.links);
    saveFolderSong(song,pathOf(target),request.from.isEmpty()?fs::path{}:pathOf(request.from));
    if(stage){
        require(!QFileInfo::exists(folder) && QDir().rename(stage->path(),folder),
                "Cannot publish the project. Choose another project name.");
        stage->setAutoRemove(false);
    }
    // From here the document has been published: reporting a failed save
    // would be wrong. Maintenance may be deferred, never the main write.
    Published result{destination,{},plan.links};
    try{
        for(auto& key:plan.absent)if(regular(mediaFile(destination,key)))registry.owned.insert(key);
        const auto stale=registry.owned-plan.required;
        for(auto& key:stale)recover(destination,key);
        registry.owned.intersect(plan.required);
        registry.links=plan.links;
        if(!path.isEmpty() && !writeRegistry(path,registry))
            result.warning="Saved. Local project bookkeeping is unavailable; automatic cleanup was skipped.";
    }catch(...){result.warning="Saved. Some unused media could not be moved to Recovery.";}
    return result;
}
QString backup(const Snapshot& request){
    require(request.content && request.content->storage.folder && request.content->storage.backup &&
            regular(request.from),"Save the project before creating a backup.");
    // The timer may have been armed hours before the folder was moved,
    // removed or replaced. Recheck ownership before creating even a directory.
    require((request.settings.isEmpty() ||
             readRegistry(registryPath(request.settings,request.from,request.content->storage)).valid) &&
            readSong(pathOf(request.from)).storage.id==request.content->storage.id,
            "The original project has changed. Save it again before making a backup.");
    auto dir=QFileInfo(request.from).dir();
    require(storage::checkedRoot(pathOf(dir.absolutePath())),"The project folder is unavailable");
    if(!dir.exists("Backups"))dir.mkdir("Backups");
    const auto base=dir.filePath("Backups");
    require(storage::checkedRoot(pathOf(base)),"The backup folder is unavailable or linked");
    const auto stamp=QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd_HHmmss-zzz")+
        "-"+QUuid::createUuid().toString(QUuid::Id128).left(8);
    auto version=QDir(base).filePath(stamp)+"/"+QFileInfo(request.from).fileName();
    return write(request,version,true).file;
}
}
