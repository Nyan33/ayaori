// SPDX-License-Identifier: GPL-3.0-only
#include "ay_host.hpp"
#include "drum_labels.hpp"
#include "project_files.hpp"
#include "../plugin_motion.hpp"
#include "window.hpp"
#include "library.hpp"
#include "update_service.hpp"
#include "../portable/dialog.hpp"
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QtConcurrentRun>
#include <cmath>

namespace ui::native {
namespace {
QString key(const AyBinding& b){return QString::fromStdString(b.id+":"+b.binarySha);}
QString key(const Package& p){return p.id+":"+p.pin;}
// A processor-only decision can also be reused on the exact same install.
// Keep declined components out of executable grants, including on disk.
Package processorOnly(Package p){
    p.editor.clear();p.editorPin.clear();p.asset.clear();p.assetPin.clear();
    return p;
}
QString companionIdentity(const Package& p){
    if(p.editor.isEmpty())return {};
    const auto bytes=QJsonDocument(QJsonArray{p.editor,p.editorPin,p.asset,p.assetPin}).toJson(QJsonDocument::Compact);
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
QString text(const std::exception& e){return QString::fromUtf8(e.what());}
bool sameInput(const Song& a,const Song& b,int t){
    const auto& x=a.tracks[t];const auto& y=b.tracks[t];
    return x.ay==y.ay && x.clips==y.clips && x.placements==y.placements &&
           a.endTick()==b.endTick() && a.bpm==b.bpm &&
           samePluginControls(a,b,t,DeviceKind::AyInstrument);
}
struct Reply {std::shared_ptr<const Result> result; QString error;};
}
Host::Host(Window& window):w(window){readGrants();}
Host::~Host(){reset();}
void Host::Lane::clear(){
    if(pending)pending->store(true,std::memory_order_relaxed);
    pending.reset();panel.reset();code.reset();input.reset();audio.reset();error.clear();command=-1;
    bank.reset();mediaJob.reset();checkedBank.clear();
}
void Host::reset(){
    review.reset();stop();endPreview(previewTrack);
    for(auto& lane:lanes)lane.clear();
    banks.clear();
    // Reopening, even in this process, must revalidate the installed files.
    for(auto& grant:grants){grant.code.reset();grant.error.clear();}
}
void Host::readGrants(){
    if(w.settingsPath.isEmpty())return;
    QFile f(w.settingsPath+".abi2.json");
    if(!f.open(QIODevice::ReadOnly) || f.size()>1024*1024)return;
    for(const auto item:QJsonDocument::fromJson(f.readAll()).array()){
        const auto obj=item.toObject();Package p;
        p.id=obj["id"].toString();p.pin=obj["sha256"].toString();p.path=obj["path"].toString();
        p.name=obj["name"].toString();p.module=obj["module"].toString();
        p.version=obj["version"].toString(); // Never infer older grants from today's manifest.
        p.editor=obj["editor"].toString();p.editorPin=obj["editorSha256"].toString();
        p.asset=obj["asset"].toString();p.assetPin=obj["assetSha256"].toString();
        if(p.id.isEmpty() || p.pin.size()!=64 || p.path.isEmpty() || grants.size()>=256)continue;
        grants.insert(key(p),Grant{p,true,{},{},obj["declinedCompanion"].toString(),obj["verifiedRelease"].toBool()});
    }
}
void Host::remember(){
    // Host-only approval, never copied with a project or a preset. Disabled
    // by default; a session-only choice is not written to any location.
    if(w.settingsPath.isEmpty())return;
    QJsonArray rows;
    for(const auto& grant:grants)if(grant.remember){
        const auto& p=grant.pkg;
        rows.push_back(QJsonObject{{"path",p.path},{"id",p.id},{"sha256",p.pin},{"module",p.module},
                         {"name",p.name},{"version",p.version},{"editor",p.editor},{"editorSha256",p.editorPin},
                         {"asset",p.asset},{"assetSha256",p.assetPin},{"declinedCompanion",grant.declinedCompanion},
                         {"verifiedRelease",grant.official}});
    }
    const auto file=w.settingsPath+".abi2.json";
    if(rows.isEmpty() && !QFileInfo::exists(file))return;
    QSaveFile f(file);const auto bytes=QJsonDocument(rows).toJson(QJsonDocument::Compact);
    if(!QDir().mkpath(QFileInfo(file).absolutePath()) || !f.open(QIODevice::WriteOnly) ||
       f.write(bytes)!=bytes.size() || !f.commit())
        w.error("Could not save plug-in permissions. Changes only apply to this session.");
}
void Host::attach(const Entry& e,int target,bool relink){
    if(target<0 || target>=MaxTracks || e.device!=Device::Ayplug || e.role!=Role::Instrument)return;
    try{
        const auto pkg=inspect(e.location,e.ayId,e.ayPin);
        const auto& prior=w.song.tracks[target].ay.binding;
        const bool keep=relink && prior && QString::fromStdString(prior->id)==pkg.id;
        chooseInstallation(target,pkg,keep);
    }catch(const std::exception& ex){w.status->setText(text(ex));}
}
void Host::relink(int t){
    if(t<0 || t>=MaxTracks || !w.song.tracks[t].ay.binding)return;
    const auto id=QString::fromStdString(w.song.tracks[t].ay.binding->id);
    QList<const Entry*> matches;
    for(int i=0;i<w.library->rowCount();++i){
        auto* e=w.library->entry(i);
        if(e && e->available() && e->device==Device::Ayplug && e->ayId==id)matches.push_back(e);
    }
    if(matches.size()==1){attach(*matches.front(),t,true);return;}
    const auto path=QFileDialog::getExistingDirectory(&w,"Locate "+id+" · choose its .ayplug folder");
    if(path.isEmpty())return;
    try{
        auto info=sdk::inspect(portable::filePath(path));
        if(info.status!=sdk::Status::ok || info.meta.id!=id.toStdString())
            throw std::runtime_error("Select the original instrument ID. The project is unchanged.");
        chooseInstallation(t,inspect(path,id,QString::fromStdString(info.meta.sha256)),true);
    }catch(const std::exception& ex){w.error(text(ex));}
}
Code Host::loadGrant(const Grant& grant) const{
    const auto& p=grant.pkg;
    if(grant.official && !updates::verifiedPinnedPlugin(p.path,p.id,p.version))
        throw std::runtime_error("Official plug-in files have changed. Reinstall or relink the original.");
    return std::make_shared<Program>(p);
}
void Host::chooseInstallation(int t,const Package& pkg,bool keep){
    ++w.libraryTicket[t];
    const auto prior=grants.value(key(pkg));
    const bool same=prior.pkg==pkg && prior.declinedCompanion.isEmpty();
    const bool generic=!prior.declinedCompanion.isEmpty() && prior.pkg==processorOnly(pkg) &&
                       prior.declinedCompanion==companionIdentity(pkg);
    if(same || generic){
        accept(t,prior.pkg,prior.remember,keep,prior.declinedCompanion,prior.official);
        return;
    }
    if(updates::verifiedPinnedPlugin(pkg.path,pkg.id,pkg.version)){
        accept(t,pkg,!w.settingsPath.isEmpty(),keep,{},true);
        return;
    }
    const auto ticket=w.libraryTicket[t];
    requireReview(pkg,true,[this,t,ticket,keep](Package chosen,bool save,QString declined){
        if(w.libraryTicket[t]!=ticket){w.status->setText("Selection changed. Choose the instrument again.");return;}
        accept(t,std::move(chosen),save,keep,std::move(declined));
    });
}
void Host::requireReview(const Package& pkg,bool canUseEditor,std::function<void(Package,bool,QString)> callback){
    review=Review{pkg,std::make_shared<const Song>(w.song),std::move(callback),canUseEditor};
    w.status->setText("Plug-in not loaded. Reinstall the official release or open Project → AYPLUG → Review local plug-in.");
}
void Host::reviewLocalInstallation(){
    if(!review)return;
    const auto request=std::move(*review);review.reset();
    if(*request.snapshot!=w.song){w.status->setText("Project changed. Choose the plug-in again before reviewing it.");return;}
    const auto& pkg=request.pkg;
    const auto prior=grants.value(key(pkg));
    auto* d=new QDialog(&w);d->setObjectName("ayTrust");d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle("Review local plug-in");
    auto* layout=new QVBoxLayout(d);
    auto* title=new QLabel(pkg.name+"   ·   "+pkg.id,d);title->setTextFormat(Qt::PlainText);
    auto font=title->font();font.setBold(true);title->setFont(font);layout->addWidget(title);
    auto* warning=new QLabel("Native code runs inside Ayaori, not in a sandbox. Only continue if you trust "
        "the publisher. Compare these fingerprints with an independently obtained release.",d);
    warning->setWordWrap(true);layout->addWidget(warning);
    auto* detail=new QPlainTextEdit(d);detail->setReadOnly(true);detail->setObjectName("ayPins");
    auto info=QDir::toNativeSeparators(pkg.path)+"\nVersion  ·  "+pkg.version+"\n\nProcessor  ·  "+pkg.module+"\nSHA-256  "+pkg.pin;
    if(!pkg.editor.isEmpty())info+="\n\nEditor  ·  "+pkg.editor+"\nSHA-256  "+pkg.editorPin;
    if(!pkg.asset.isEmpty())info+="\nAsset  ·  "+pkg.asset+"\nSHA-256  "+pkg.assetPin;
    if(!prior.pkg.id.isEmpty() && prior.pkg.version.isEmpty())
        info+="\n\nOlder approval without a version. Please review this installation once.";
    detail->setPlainText(info);layout->addWidget(detail,1);
    auto* ui=new QCheckBox(pkg.asset.isEmpty()?"Also allow this editor":"Also allow this editor and its artwork",d);
    ui->setObjectName("allowAyEditor");ui->setVisible(request.canUseEditor && !pkg.editor.isEmpty());layout->addWidget(ui);
    auto* save=new QCheckBox("Remember this exact installation for future projects on this computer",d);
    save->setObjectName("rememberAyBuild");save->setEnabled(!w.settingsPath.isEmpty());layout->addWidget(save);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,d);
    auto* ok=buttons->button(QDialogButtonBox::Ok);ok->setText("Approve exact installation");
    ok->setObjectName("approveAyBuild");ok->setAutoDefault(false);
    buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,d,&QDialog::reject);
    connect(buttons,&QDialogButtonBox::accepted,d,&QDialog::accept);
    connect(d,&QDialog::accepted,this,[this,request,save,ui]{
        if(*request.snapshot!=w.song){w.status->setText("Project changed. Choose the plug-in again.");return;}
        const auto& pkg=request.pkg;
        try{
            if(inspect(pkg.path,pkg.id,pkg.pin)!=pkg)
                throw std::runtime_error("Plug-in changed; select it again.");
            const bool companion=request.canUseEditor && ui->isChecked();
            request.apply(companion?pkg:processorOnly(pkg),save->isChecked(),
                          companion?QString{}:companionIdentity(pkg));
        }catch(const std::exception& e){w.status->setText(text(e));}
    });
    d->resize(std::min(680,w.width()-36),std::min(pkg.editor.isEmpty()?326:436,w.height()-26));
    d->show();d->raise();d->activateWindow();buttons->button(QDialogButtonBox::Cancel)->setFocus();
}
void Host::accept(int t,Package pkg,bool persist,bool keep,QString declined,bool official)try{
    if(w.song.tracks[t].externalFx.source.binding)
        throw std::runtime_error("Remove the VST3 print before attaching an AYPLUG instrument. Studio effects are supported.");
    const auto prior=grants.value(key(pkg));
    Code code;
    if(prior.code && prior.pkg==pkg){
        // Recheck the new approval without tearing down the original
        // instance's editor when a second track uses the same package.
        prior.code->checkInstallation();
        code=prior.code;
    }else code=loadGrant(Grant{pkg,persist,{},{},declined,official});
    sdk::Instance control(*code->module,Rate);
    const auto pin=keep?w.song.tracks[t].ay.binding->bankSha:std::string{};
    if(!pin.empty() && !code->acceptsMedia())
        throw std::runtime_error("The replacement cannot use this track's saved media bank.");
    auto currentBank=banks.value(pin);
    const bool sameBinary=keep && w.song.tracks[t].ay.binding->binarySha==code->module->metadata().sha256;
    if(keep && !pin.empty() && !currentBank && !sameBinary){
        // A new binary may only migrate after proving it can restore this
        // exact media+patch pair. A same-binary relink can leave it missing.
        currentBank=project::recallBank(w.file,pin,code->module->metadata().id==IvoryId,
                                       w.song.storage.folder,w.linkedProjectFiles.value(project::ivoryKey(pin)));
    }
    const bool deferred=keep && !pin.empty() && !currentBank;
    if(keep && !deferred && ((currentBank && !control.bind(currentBank->bytes)) ||
                             !control.load(w.song.tracks[t].ay.binding->state)))
        throw std::runtime_error("The new build rejected this preset. The original project is unchanged.");
    auto source=std::make_shared<AyBinding>(code->binding(
        deferred?w.song.tracks[t].ay.binding->state:control.save(),pin));
    // Roll back before altering the UI if a callback or capability fails.
    auto test=std::make_unique<Song>(w.song);
    if(!test->activate(t))throw std::runtime_error("Cannot activate this track");
    const bool preserve=keep && w.song.tracks[t].ay.binding->id==source->id &&
        w.song.tracks[t].ay.binding->binarySha==source->binarySha;
    if(!preserve)test->orphanSource(t);
    auto& tentative=test->tracks[t];tentative.ay.binding=source;tentative.generator=-1;
    tentative.sample={};tentative.external={};test->rack.instruments[t]={};
    if(!test->valid())throw std::runtime_error("This instrument cannot preserve the existing slides or expression. Use a new track.");
    if(pin.empty() || currentBank)
        (void)synthesize(*code,*source,Rate,256,{},false,{},currentBank?currentBank->bytes:sdk::BankPtr{});
    if(currentBank && !cacheMedia(currentBank))throw std::runtime_error("Media limit reached.");
    auto before=std::make_unique<Song>(w.song);
    if(w.roll->armed())w.stopKeys();
    if(!preserve)w.song.orphanSource(t);
    w.activateTrack(t,pkg.name);
    auto& row=w.song.tracks[t];row.ay.binding=source;row.generator=-1;
    row.sample={};row.external={};w.song.rack.instruments[t]={};
    grants.insert(key(pkg),Grant{pkg,persist,code,{},declined,official});
    if(*before==w.song)w.publish();
    else if(!w.commit(*before)){
        if(prior.pkg.id.isEmpty())grants.remove(key(pkg));else grants.insert(key(pkg),prior);
        throw std::runtime_error("AYPLUG instrument was not attached");
    }
    // activateTrack initially fitted an empty slot, before the AyPlug binding
    // existed. Show Kick/Snare/Hats when creating a kit, not octave four.
    if(!before->tracks[t].active && hasForgeMap(row.ay))w.roll->fitPitchRange(t,0,true);
    if(!preserve)lanes[t].panel.reset();
    if(prior.remember!=persist || (persist && (prior.pkg!=pkg || prior.declinedCompanion!=declined || prior.official!=official)))remember();
    w.sound.stopPreview();w.sound.stopAudition();
    if(w.track!=t)w.select(t,w.slot);
    w.mixer->inspect(t);
    open(t);
}catch(const std::exception& e){w.status->setText(text(e));}
void Host::refresh(){
    for(int t=0;t<MaxTracks;++t){
        auto& lane=lanes[t];
        const auto& binding=w.song.tracks[t].ay.binding;
        if(previewTrack==t && previewBinding.lock()!=binding)endPreview(t);
        if(!binding){
            if(previewTrack==t)endPreview(t);
            lane.clear();continue;
        }
        auto grant=grants.find(key(*binding));
        if(grant==grants.end()){
            if(previewTrack==t)endPreview(t);
            lane.clear();lane.error="Missing instrument. Relink a trusted .ayplug package.";continue;
        }
        try{
            // Avoid retrying a failed load on each note edit. A fresh
            // open or an explicit relink will revalidate the installation.
            if(!grant->error.isEmpty()){lane.clear();lane.error=grant->error;continue;}
            if(!grant->code)grant->code=loadGrant(*grant);
            if(lane.code!=grant->code){
                if(previewTrack==t)endPreview(t);
                lane.clear();lane.code=grant->code;
            }
            lane.code->verify(*binding);
            findBank(t);
            if(lane.panel)lane.panel->sync(*binding);
            if(!mediaReady(t)){
                if(previewTrack==t)endPreview(t);
                if(lane.pending)lane.pending->store(true,std::memory_order_relaxed);
                lane.pending.reset();lane.input.reset();lane.audio.reset();
                if(!lane.mediaJob && lane.error.isEmpty())lane.error="Media bank missing. Relink the original file.";
                continue;
            }
            if(lane.input && sameInput(*lane.input,w.song,t))continue;
            schedule(t);
        }catch(const std::exception& e){
            if(previewTrack==t)endPreview(t);
            lane.clear();lane.error=text(e);
            if(!grant->code)grant->error=lane.error;
        }
    }
    if(playQueued && !waiting())playQueued=false;
}
void Host::schedule(int t){
    auto& lane=lanes[t];
    if(lane.pending)lane.pending->store(true,std::memory_order_relaxed);
    lane.pending=std::make_shared<std::atomic_bool>(false);
    lane.input=std::make_shared<const Song>(w.song);lane.audio.reset();lane.error.clear();
    auto job=new QFutureWatcher<Reply>(this);
    connect(job,&QFutureWatcher<Reply>::finished,this,[this,t,job,cancel=lane.pending]{
        auto reply=job->result();job->deleteLater();
        auto& current=lanes[t];
        if(current.pending!=cancel)return;
        current.pending.reset();
        current.audio=std::move(reply.result);current.error=reply.error;
        w.rebuildLive(true);
        if(!current.error.isEmpty())w.status->setText(w.trackTitle(t)+": "+current.error);
        if(playQueued && !waiting()){
            playQueued=false;
            if(!w.sound.playing() && current.error.isEmpty())w.togglePlay();
        }
    });
    job->setFuture(QtConcurrent::run([song=lane.input,code=lane.code,t,cancel=lane.pending,
                                    media=lane.bank?lane.bank->bytes:sdk::BankPtr{}]()->Reply{
        try{
            if(cancel->load(std::memory_order_relaxed))return {};
            return {std::make_shared<Result>(render(*code,*song,t,Rate,0,true,cancel,media)),{}};
        }catch(const std::exception& e){return {{},text(e)};}
    }));
}
bool Host::ready(int t) const{
    return t>=0 && t<MaxTracks && lanes[t].audio && lanes[t].input && sameInput(*lanes[t].input,w.song,t);
}
bool Host::missing(int t) const{
    return t>=0 && t<MaxTracks && w.song.tracks[t].ay.binding && (!lanes[t].code || !lanes[t].error.isEmpty());
}
bool Host::waiting() const{
    return std::any_of(lanes.begin(),lanes.end(),[](const auto& lane){return bool(lane.pending || lane.mediaJob);});
}
bool Host::queuePlay(){
    if(!waiting())return false;
    playQueued=!playQueued;
    w.status->setText(playQueued?"Preparing instrument audio…":"Playback cancelled.");
    return true;
}
AyAudio Host::snapshot(const Song& source) const{
    AyAudio out{};
    for(int t=0;t<MaxTracks;++t){
        const auto& lane=lanes[t];
        if(lane.audio && lane.input && sameInput(*lane.input,source,t))out[t]=lane.audio->stem;
    }
    return out;
}
Printer Host::printer() const{
    Printer print;
    for(int t=0;t<MaxTracks;++t){
        print.modules[t]=lanes[t].code;
        if(const auto b=bank(t))print.media[t]=b->bytes;
    }
    return print;
}
AyAudio Printer::run(const Song& song,ExportSpec opts,ExportMonitor* monitor) const{
    AyAudio audio{};
    if(opts.encoding==Encoding::Midi1)return audio;
    const int bus=int(opts.source);
    Stop cancel;
    if(monitor)cancel=Stop(&monitor->cancel,[](std::atomic_bool*){});
    for(int t=0;t<MaxTracks;++t){
        if(!song.tracks[t].ay.binding || (bus>=0 && opts.source!=Bus::Stems && bus!=t))continue;
        if(!modules[t])throw std::runtime_error("Missing AYPLUG instrument. Relink it before exporting audio.");
        try{audio[t]=render(*modules[t],song,t,opts.rate,opts.end,false,cancel,media[t]).stem;}
        catch(...){if(monitor)monitor->report(0);throw;}
    }
    return audio;
}
uint32_t Host::meters(int t,uint8_t* out,uint32_t cap) const noexcept{
    if(t<0 || t>=MaxTracks || !w.sound.playing() || !lanes[t].audio)return 0;
    return lanes[t].audio->read(w.sound.position(),out,cap);
}
void Host::endPreview(int t,uint32_t id){
    if(t<0 || previewTrack!=t)return;
    if(id){w.sound.ayKeys.release(id);return;}
    previewTrack=-1;previewBinding.reset();
    if(w.sound.previewGeneration()==previewGeneration)w.sound.stopPreview();
}
bool Host::preview(int t,uint64_t id,int midi,float velocity,uint32_t parameter,int program){
    if(t<0 || t>=MaxTracks || midi<0 || midi>127 || !std::isfinite(velocity) || velocity<0 || velocity>1)return false;
    auto& sound=w.sound;
    if(!velocity)return previewTrack!=t || sound.ayKeys.release(id);
    auto& lane=lanes[t];const auto b=w.song.tracks[t].ay.binding;
    if(!lane.code || !b){w.status->setText("Relink the missing AYPLUG instrument first.");return false;}
    const auto input=bank(t);
    if(!b->bankSha.empty() && !input){w.status->setText("Relink the missing media bank first.");return false;}
    if(b->command(midi)){lane.command=midi;return true;}
    if(previewTrack!=t || sound.previewGeneration()!=previewGeneration || previewBinding.lock()!=b){
        sound.stopAudition();sound.stopPreview();
        previewGeneration=sound.previewGeneration();previewTrack=t;previewBinding=b;
    }
    try{
        sound.ayKeys.prepare(t,lane.code,b,input?input->bytes:sdk::BankPtr{},parameter,program);
        // Publish before opening a cold device: start() may pull its first
        // buffer immediately, before control returns to this event handler.
        if(!sound.ayKeys.note(id,midi,velocity,lane.command,!id || parameter))
            w.status->setText("Live preview overflow. Notes stopped; try again.");
        else if(sound.openOutput())return true;
        else w.status->setText("Audio preview unavailable.");
    }catch(const std::exception& e){w.status->setText(text(e));}
    endPreview(t);return false;
}
void Host::open(int t,bool armAutomation){
    if(t<0 || t>=MaxTracks || !w.song.tracks[t].ay.binding)return;
    auto& lane=lanes[t];
    if(!lane.code){
        w.status->setText(lane.error.isEmpty()?"Instrument not loaded. Use Project → AYPLUG → Relink instrument.":lane.error);
        return;
    }
    try{
        if(!lane.panel){
            const auto& binding=*w.song.tracks[t].ay.binding;
            const auto grant=grants.constFind(key(binding));
            const auto& pkg=lane.code->pkg;
            // Do not open a new companion from an altered catalog tree.
            // Re-showing the already loaded panel performs no new load.
            if(grant!=grants.cend() && grant->official && !pkg.editor.isEmpty() &&
               !updates::verifiedPinnedPlugin(pkg.path,pkg.id,pkg.version)){
                w.status->setText("Editor files have changed. Reinstall or relink the original.");
                return;
            }
            lane.panel=createPanel(*this,t,lane.code,binding);
        }
        lane.panel->present();
        if(armAutomation)lane.panel->armAutomation();
    }catch(const std::exception& ex){w.status->setText(text(ex));}
}
bool Host::apply(int t,const sdk::State& bytes){
    if(!mediaReady(t))return false;
    auto value=lanes[t].code->binding(bytes,w.song.tracks[t].ay.binding->bankSha);
    if(value==*w.song.tracks[t].ay.binding)return true;
    auto before=std::make_unique<Song>(w.song);
    w.song.tracks[t].ay.binding=std::make_shared<const AyBinding>(std::move(value));
    return w.commit(*before);
}
void Host::forget(int t){
    if(t<0 || t>=MaxTracks || !w.song.tracks[t].ay.binding)return;
    grants.remove(key(*w.song.tracks[t].ay.binding));remember();w.publish();
}
void Host::menu(QMenu* project){
    auto* menu=project->addMenu("AYPLUG");menu->setObjectName("ayMenu");
    auto* edit=menu->addAction("Open instrument…",this,[this]{open(w.track);});
    auto* rebind=menu->addAction("Relink instrument…",this,[this]{relink(w.track);});
    auto* local=menu->addAction("Review local plug-in…",this,[this]{reviewLocalInstallation();});
    local->setObjectName("reviewAyInstall");
    local->setToolTip("Review the last blocked installation. Opens only when selected.");
    connect(menu,&QMenu::aboutToShow,this,[this,local]{local->setEnabled(review.has_value());});
    auto* media=menu->addAction("Open media bank…",this,[this]{chooseBank(w.track,false);});
    auto* original=menu->addAction("Relink original bank…",this,[this]{chooseBank(w.track,true);});
    media->setObjectName("ayOpenBank");original->setObjectName("ayRelinkBank");
    auto* save=menu->addAction("Save new preset…",this,[this]{savePreset(w.track);});
    auto* load=menu->addAction("Load preset…",this,[this]{loadPreset(w.track);});
    auto* factory=menu->addAction("Load factory preset…",this,[this]{loadPreset(w.track,{},true);});
    factory->setObjectName("ayFactoryPreset");
    menu->addSeparator();
    auto* revoke=menu->addAction("Forget approval",this,[this]{forget(w.track);});
    connect(menu,&QMenu::aboutToShow,this,[this,edit,rebind,save,load,revoke,media,original,factory]{
        const auto& b=w.song.tracks[w.track].ay.binding;
        edit->setEnabled(bool(b));rebind->setEnabled(bool(b));
        const auto& code=lanes[w.track].code;
        media->setVisible(code && code->acceptsMedia());
        if(media->isVisible()){
            const auto title=bankTitle(code->module->metadata().id);
            media->setText("Open "+title+"…");
            original->setText("Relink original "+title+"…");
        }
        original->setVisible(media->isVisible() && b && !b->bankSha.empty());
        load->setEnabled(b && mediaReady(w.track));save->setEnabled(load->isEnabled());
        factory->setVisible(code && !factoryFolder(code->pkg.path).isEmpty());
        factory->setEnabled(load->isEnabled());
        revoke->setEnabled(b && grants.contains(key(*b)));
    });
}
} // namespace ui::native
