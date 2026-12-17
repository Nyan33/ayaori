// SPDX-License-Identifier: GPL-3.0-only
#include "ay_host.hpp"
#include "kinu_factory.hpp"
#include <cmath>
#include "project_files.hpp"
#include "window.hpp"
#include "../project.hpp"
#include "../portable/dialog.hpp"
#include "aypreset.hpp"
#include <algorithm>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QPointer>
#include <QProgressDialog>
#include <QScopedValueRollback>
#include <QtConcurrentRun>

namespace ui::native {
namespace {
struct Restore {Media bank;QString error;};
struct Import {Media bank;std::shared_ptr<const AyBinding> binding;QString error;};
bool isIvory(const Code& code){return code && code->module->metadata().id==IvoryId;}
QString text(const std::exception& e){return QString::fromUtf8(e.what());}
std::string mediaKind(std::string_view id){
    if(id==IvoryId)return "sf2";
    if(id==KinuId)return "kinu";
    if(id==NoRefId)return "nrb";
    return "bank";
}
preset::Media mediaKey(std::string_view id,const Media& bank){
    return bank?preset::Media{mediaKind(id),bank->bytes->key()}:preset::Media{};
}
// A preset is not a trusted search path. The only secondary read allowed is
// the exact digest-named bank under a verified local factory or user tree.
// An explicitly selected standalone preset can use an already bound bank.
QString mediaRoot(const Package& pkg,const QString& presets){
    if(!presets.isEmpty() && presets==factoryFolder(pkg.path))return pkg.path;
    const auto here=portable::filePath(presets);
    const auto base=here.parent_path().parent_path().parent_path();
    const auto user=portable::Location::external(portable::filePath(pkg.path),pkg.id.toStdString()).at(base);
    if(user.directory()==here && user.present())
        return QDir::fromNativeSeparators(portable::display(here.parent_path()));
    return {};
}
// "Missing" alone allows fallback. Never skip a present but unreadable,
// linked, non-canonical or damaged user bank in favour of a factory copy.
QString mediaCandidate(const QString& root,const std::string& sha){
    auto local=[](const QFileInfo& item,bool folder){
        if(item.isSymbolicLink() || item.isJunction() || item.absoluteFilePath().startsWith("//"))
            throw std::runtime_error("Linked preset media is not supported.");
        if(std::filesystem::symlink_status(portable::filePath(item.absoluteFilePath())).type()==
           std::filesystem::file_type::not_found)return false;
        if(item.absoluteFilePath()!=item.canonicalFilePath() || !(folder?item.isDir():item.isFile()))
            throw std::runtime_error("Invalid preset media location.");
        return true;
    };
    const QFileInfo dir(QDir(root).filePath("media"));
    if(!local(dir,true))return {};
    const QFileInfo path(QDir(dir.absoluteFilePath()).filePath(QString::fromStdString(sha)+".bin"));
    return local(path,false)?path.absoluteFilePath():QString{};
}
Media resolvePresetBank(const Code& code,const QString& presets,const preset::Media& need,
                        const Media& oldBank,const QString& projectFile){
    if(need.kind.empty())return {};
    const auto& id=code->module->metadata().id;
    if(!code->acceptsMedia() || need.kind!=mediaKind(id))
        throw std::runtime_error("This instrument cannot use the preset's bank type.");
    const bool match=mediaKey(id,oldBank)==need;
    // A SoundFont stays a separately selected user file. Only a playback
    // bank produced by Kinu or NoRef has an automatic portable location.
    if(id==KinuId || id==NoRefId){
        // Only consult the current project for this explicit preset load.
        if(!projectFile.isEmpty()){
            const auto local=projectFile+".media/media/"+QString::fromStdString(need.sha256)+".bin";
            if(QFileInfo::exists(local) || QFileInfo(local).isSymbolicLink())
                return recallMedia(projectFile,need.sha256,false);
        }
        const auto root=mediaRoot(code->pkg,presets);
        if(!root.isEmpty()){
            auto path=mediaCandidate(root,need.sha256);
            const bool factory=root==code->pkg.path;
            if(path.isEmpty() && !factory)path=mediaCandidate(code->pkg.path,need.sha256);
            if(!path.isEmpty()){
                auto content=readMediaFile(path,false);
                if(content->key()!=need.sha256)
                    throw std::runtime_error("The bank fingerprint does not match the preset.");
                return match?oldBank:describeMedia(std::move(content),false);
            }
            if(factory)throw std::runtime_error("Factory media missing. Restore the package's media folder.");
        }
    }
    if(match)return oldBank;
    throw std::runtime_error("Load the matching "+mediaKind(id)+" bank first, then reopen this preset.");
}
Import openPreset(const Code& code,const QString& file,bool factory,const Media& oldBank,const QString& project){
    const auto& id=code->module->metadata().id;
    const QFileInfo info(file);
    if(info.absoluteFilePath().startsWith("//") || !info.isFile() ||
       info.isSymbolicLink() || info.isJunction() || info.absoluteFilePath()!=info.canonicalFilePath() ||
       info.suffix().compare("aypreset",Qt::CaseInsensitive) ||
       (factory && info.absolutePath()!=factoryFolder(code->pkg.path)))
        throw std::runtime_error("Choose a local .aypreset in the correct folder.");
    QFile input(info.absoluteFilePath());
    if(!input.open(QIODevice::ReadOnly) || input.size()<0 || input.size()>qint64(preset::max_bytes))
        throw std::runtime_error("Cannot read this preset or it exceeds the state limit.");
    const auto raw=input.read(qint64(preset::max_bytes)+1);
    if(input.error()!=QFile::NoError || raw.size()!=input.size())
        throw std::runtime_error("Could not read the entire preset.");
    const std::span<const uint8_t> bytes{reinterpret_cast<const uint8_t*>(raw.constData()),size_t(raw.size())};
    const auto need=preset::required_media(bytes,id);
    auto bank=resolvePresetBank(code,info.absolutePath(),need,oldBank,project);
    const auto patch=preset::decode(bytes,id,mediaKey(id,bank));
    const auto proposed=code->binding(patch.state,need.sha256);
    sdk::Instance trial(*code->module,Rate);
    code->restore(trial,proposed,bank?bank->bytes:sdk::BankPtr{});
    auto canonical=std::make_shared<AyBinding>(code->binding(trial.save(),need.sha256));
    sdk::Instance proof(*code->module,Rate);
    code->restore(proof,*canonical,bank?bank->bytes:sdk::BankPtr{});
    return {std::move(bank),std::move(canonical),{}};
}
}
sdk::BankPtr Host::savedBank(const std::string& id) const{
    const auto entry=banks.value(id);
    return entry?entry->bytes:sdk::BankPtr{};
}
Media Host::bank(int t) const{
    if(t<0 || t>=MaxTracks)return {};
    const auto& b=w.song.tracks[t].ay.binding;
    const auto& media=lanes[t].bank;
    return b && media && media->bytes->key()==b->bankSha?media:Media{};
}
bool Host::mediaReady(int t) const{
    if(t<0 || t>=MaxTracks || !lanes[t].code)return false;
    const auto& b=w.song.tracks[t].ay.binding;
    return b && (b->bankSha.empty() || bank(t));
}
bool Host::cacheMedia(const Media& media){
    // Bound total retained memory incl. undo. Multiple tracks with the
    // same digest share one owner. Reset/reopen releases old revisions.
    constexpr uint64_t limit=512ull*1024*1024;
    const auto& key=media->bytes->key();
    uint64_t usage=media->bytes->bytes().size();
    for(auto i=banks.cbegin();i!=banks.cend();++i)
        if(i.key()!=key)usage+=i.value()->bytes->bytes().size();
    if(usage>limit)return false;
    w.missingProjectBanks.remove(QString::fromStdString(key));
    banks.insert(key,media);return true;
}
void Host::findBank(int t){
    auto& lane=lanes[t];
    const auto& b=w.song.tracks[t].ay.binding;
    const auto& pin=b->bankSha;
    if(pin.empty() || banks.contains(pin)){
        const auto next=banks.value(pin);
        if(next!=lane.bank && previewTrack==t)endPreview(t);
        lane.bank=next;
        lane.mediaJob.reset();
        lane.checkedBank=pin;
        return;
    }
    if(lane.checkedBank==pin)return;
    if(previewTrack==t)endPreview(t);
    lane.bank.reset();lane.checkedBank=pin;
    lane.mediaJob.reset();lane.error.clear();
    if(w.file.isEmpty()){
        lane.error="Media bank missing. Relink the original file.";
        return;
    }
    const auto task=std::make_shared<std::atomic_bool>(false);
    lane.mediaJob=task;
    auto* job=new QFutureWatcher<Restore>(this);
    connect(job,&QFutureWatcher<Restore>::finished,this,[this,job,t,task,pin]{
        const auto result=job->result();job->deleteLater();
        auto& lane=lanes[t];
        if(lane.mediaJob!=task || lane.checkedBank!=pin)return;
        lane.mediaJob.reset();
        if(result.bank && cacheMedia(result.bank)){w.publish();return;}
        w.missingProjectBanks.insert(QString::fromStdString(pin));
        lane.error=result.error.isEmpty()?QString("Media limit reached. Close and reopen the project."):result.error;
        w.status->setText(w.trackTitle(t)+": "+lane.error);
        if(playQueued && !waiting())playQueued=false;
        w.mixer->sync();
        if(!w.file.isEmpty())w.showMissingAssets();
    });
    const auto link=w.linkedProjectFiles.value(project::ivoryKey(pin));
    job->setFuture(QtConcurrent::run([file=w.file,pin,link,folder=w.song.storage.folder,
                                      soundFont=isIvory(lane.code)]()->Restore{
        try{return {project::recallBank(file,pin,soundFont,folder,link),{}};}
        catch(const std::exception& e){return {{},QString("Bank missing or invalid. Relink the original media. %1").arg(text(e))};}
    }));
}
void Host::savePreset(int t)try{
    if(choosing || !mediaReady(t))return;
    const auto& pkg=lanes[t].code->pkg;
    auto home=portable::Location::external(portable::filePath(pkg.path),pkg.id.toStdString());
    const auto& b=*w.song.tracks[t].ay.binding;
    const auto media=bank(t);
    const auto bytes=preset::encode(b.id,b.state,mediaKey(b.id,media));
    std::function<void(const portable::Location&)> copyBank;
    if(media && (b.id==KinuId || b.id==NoRefId)){
        copyBank=[media](const portable::Location& dest){
            sdk::MediaStore store(dest.prepareMediaRoot());
            store.persist(media->bytes).get();
        };
    }
    const auto result=portable::saveDialog(&w,home,"Save instrument preset","aypreset",bytes,std::move(copyBank));
    if(!result.isEmpty())w.status->setText("Saved "+QFileInfo(result).fileName());
}catch(const std::exception& e){w.error(text(e));}
void Host::loadPreset(int t,QString file,bool factory){
    prepare(t,factory?Source::FactoryPreset:Source::Preset,&w,{},{},std::move(file));
}
int Host::chooseBank(int t,bool relink,QWidget* dialogOwner,
                     sdk::BankPtr generated,std::function<bool()> stillCurrent){
    return prepare(t,relink?Source::OriginalBank:Source::NewBank,dialogOwner,
                   std::move(generated),std::move(stillCurrent),{});
}
int Host::prepare(int t,Source source,QWidget* dialogOwner,sdk::BankPtr generated,
                  std::function<bool()> stillCurrent,QString file)try{
    const bool relink=source==Source::OriginalBank;
    const bool factory=source==Source::FactoryPreset;
    const bool patch=factory || source==Source::Preset;
    if(choosing || t<0 || t>=MaxTracks || !lanes[t].code)return -1;
    const auto code=lanes[t].code;
    const auto prior=w.song.tracks[t].ay.binding;
    if(!prior || (patch ? !mediaReady(t) : !code->acceptsMedia()) || (relink && prior->bankSha.empty()) ||
       (generated && (relink || !mediaReady(t))))return -1;
    const auto oldBank=bank(t);
    choosing=true;
    QPointer<Host> live(this);
    // No reentrant bank chooser through the synchronous companion API.
    struct Guard {QPointer<Host> host;bool& flag;~Guard(){if(host)flag=false;}};
    Guard guard{live,choosing};
    const auto ticket=w.libraryTicket[t];
    const bool soundFont=isIvory(code);
    const auto& id=code->module->metadata().id;
    if(!generated && file.isEmpty()){
        QString title,folder,filter;
        if(patch){
            title=factory?"Load factory preset":"Load instrument preset";
            const auto home=portable::Location::external(portable::filePath(code->pkg.path),id);
            folder=factory?factoryFolder(code->pkg.path):portable::initialFolder(home);
            if(!factory && w.song.storage.folder && !w.file.isEmpty() && (id==KinuId || id==NoRefId)){
                const auto local=QFileInfo(w.file).dir().filePath("Presets");
                if(storage::checkedRoot(pathOf(local)) &&
                   !QDir(local).entryList({id==KinuId?"Kinu-*.aypreset":"NoRef-*.aypreset"},
                                         QDir::Files|QDir::NoSymLinks).isEmpty())folder=local;
            }
            if(factory && folder.isEmpty())throw std::runtime_error("No local factory preset folder.");
            filter="AYPLUG preset (*.aypreset)";
        }else{
            title=(relink?"Relink ":"Open ")+bankTitle(id);
            filter=bankFilter(id);
        }
        if(factory && id==KinuId){
            // Preview a privately restored DSP instance, never the project binding.
            // No new Undo step, preset assignment, or permanent change on Cancel.
            const auto index=kinu::index(folder);
            const auto projectFile=w.song.storage.folder?w.file:QString{};
            std::optional<unsigned> owned;
            auto stop=[&]{
                if(live && owned && w.sound.previewGeneration()==*owned)w.sound.stopPreview();
                owned.reset();
            };
            auto render=[code,oldBank,projectFile](const QString& name,const kinu::Stop& token)->SamplePtr{
                auto p=openPreset(code,name,true,oldBank,projectFile);
                constexpr int frames=Rate*3/4;
                auto stem=synthesize(*code,*p.binding,Rate,frames,
                    {{0,AY_ON,0,1,0,60,.8f,0},{Rate/3,AY_OFF,0,1,0,60,0,0}},false,token,
                    p.bank?p.bank->bytes:sdk::BankPtr{}).stem;
                auto sample=std::make_shared<Sample>();sample->rate=Rate;sample->channels=2;
                sample->pcm.resize(frames*2);
                for(const auto& block:stem->chunks){
                    const int start=block.index*AyStem::Block;
                    for(int i=0;i<2*std::min(AyStem::Block,frames-start);++i){
                        const auto v=block.pcm[i];const int at=start+i/2;
                        const float edge=std::min({1.f,(at+1)/48.f,(frames-at)/240.f});
                        sample->pcm[2*start+i]=int16_t(std::lround((std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f)*edge*32767));
                    }
                }
                return sample;
            };
            file=kinu::browse(dialogOwner?dialogOwner:&w,index,prior->bankSha,std::move(render),
                [&](SamplePtr sample){
                    if(!live || ticket!=w.libraryTicket[t] || code!=lanes[t].code ||
                       prior!=w.song.tracks[t].ay.binding || !w.sound.previewSample(std::move(sample)))return false;
                    owned=w.sound.previewGeneration();return true;
                },stop);
        }else file=QFileDialog::getOpenFileName(dialogOwner?dialogOwner:&w,title,folder,filter,nullptr,
                             QFileDialog::DontResolveSymlinks |
                             (w.testing?QFileDialog::DontUseNativeDialog:QFileDialog::Options{}));
        if(file.isEmpty())return 0;
    }
    const auto unchanged=[&]{return live && ticket==w.libraryTicket[t] && code==lanes[t].code &&
                                      prior==w.song.tracks[t].ay.binding && oldBank==bank(t) &&
                                      (!stillCurrent || stillCurrent());};
    if(!unchanged())return -1;
    endPreview(t);
    // File and module parsing are kept off the UI thread as well as the
    // sound callback. Hold the parent modal until the complete patch is
    // validated, so the companion does not switch its selection early.
    QFutureWatcher<Import> job;
    QEventLoop event;
    connect(&job,&QFutureWatcher<Import>::finished,&event,&QEventLoop::quit);
    const auto projectFile=w.song.storage.folder?w.file:QString{};
    job.setFuture(QtConcurrent::run([code,prior,file,soundFont,relink,oldBank,generated,patch,factory,projectFile]()->Import{
        try{
            if(patch)return openPreset(code,file,factory,oldBank,projectFile);
            auto bytes=generated?generated:readMediaFile(file,soundFont);
            const bool same=bytes->key()==prior->bankSha;
            if(relink && !same)throw std::runtime_error("Different SHA-256. Choose the original bank to relink.");
            auto bank=same && oldBank?oldBank:describeMedia(std::move(bytes),soundFont);
            sdk::Instance draft(*code->module,Rate);
            if(same)code->restore(draft,*prior,bank->bytes);
            else{
                if(!draft.bind(bank->bytes))throw std::runtime_error("Instrument rejected this media bank");
                // Kinu carries a complete patch, including macros. Do not
                // overwrite its controls with the previous sound. A vocal
                // bank or SoundFont replaces content, not host settings.
                const bool keepControls=soundFont || code->module->metadata().id==NoRefId;
                if(keepControls && (oldBank || prior->bankSha.empty())){
                    sdk::Instance old(*code->module,Rate);
                    code->restore(old,*prior,oldBank?oldBank->bytes:sdk::BankPtr{});
                    const auto& api=draft.api();
                    for(uint32_t i=0;i<api.parameter_count;++i){
                        const auto param=api.parameters[i].id;
                        if(soundFont && param==IvoryProgram)continue;
                        if(!draft.set(param,old.get(param)))throw std::runtime_error("Cannot preserve instrument controls");
                    }
                }
            }
            auto b=std::make_shared<AyBinding>(code->binding(draft.save(),bank->bytes->key()));
            sdk::Instance proof(*code->module,Rate);
            code->restore(proof,*b,bank->bytes);
            return {std::move(bank),std::move(b),{}};
        }catch(const std::exception& e){return {{},{},text(e)};}
    }));
    if(!job.isFinished()){
        QProgressDialog pending(patch?"Preparing preset…":"Preparing media bank…",QString{},0,0,dialogOwner?dialogOwner:&w);
        pending.setWindowModality(Qt::ApplicationModal);
        pending.setCancelButton(nullptr);pending.setMinimumDuration(120);
        QTimer::singleShot(120,&pending,[&]{if(!job.isFinished())pending.show();});
        event.exec(QEventLoop::ExcludeUserInputEvents);
    }
    if(!unchanged())return -1;
    const auto result=job.result();
    if(!result.binding){
        if(generated)w.status->setText(result.error);else w.error(result.error);
        return -1;
    }
    if(result.bank && !cacheMedia(result.bank)){w.error("Media limit reached. Save, then reopen to clear old media from Undo.");return -1;}
    if(result.bank && soundFont && !generated && !patch && !file.isEmpty())
        w.linkedProjectFiles.insert(project::ivoryKey(result.bank->bytes->key()),QFileInfo(file).absoluteFilePath());
    if(*result.binding==*prior && (oldBank || !result.bank))return 1;
    if(*result.binding==*prior){
        findBank(t);
        w.publish(); // a matching relink changes availability, not the project
    }else{
        auto before=std::make_unique<Song>(w.song);
        w.song.tracks[t].ay.binding=result.binding;
        if(!w.commit(*before))return -1;
    }
    w.status->setText((relink?"Relinked ":"Loaded ")+(patch?QFileInfo(file).fileName():result.bank->label));
    return 1;
}catch(const std::exception& e){w.error(text(e));return -1;}
bool Host::saveBanks(const QString& path){
    std::vector<sdk::BankPtr> copy;
    for(int t=0;t<MaxTracks;++t){
        if(auto media=bank(t);media && std::find(copy.begin(),copy.end(),media->bytes)==copy.end())
            copy.push_back(media->bytes);
    }
    if(copy.empty())return true;
    // Saving untrusted/missing data keeps its original hash and never runs
    // the module just to retrieve it. Save As copies only verified banks.
    if(std::filesystem::exists(pathOf(path)))(void)readSong(pathOf(path));
    sdk::MediaStore store(mediaDirectory(path,true));
    for(const auto& bytes:copy)store.persist(bytes).get();
    return true;
}
} // namespace ui::native
