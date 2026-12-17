// SPDX-License-Identifier: GPL-3.0-only
#include "ay_runtime.hpp"
#include "../plugin_motion.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ui::native {
namespace {
void require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
std::filesystem::path filePath(const QString& path){
#ifdef _WIN32
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(path.toStdString());
#endif
}
// No links, escaping names, UNC substitutions or symlinked parents. Require
// exactly the canonical path that appears in the consent dialog.
void exactPath(const QString& path,bool directory=false){
    QFileInfo f(path);
    require(!path.startsWith("//") && f.isAbsolute() && !f.isSymbolicLink() &&
            !f.isJunction() && f.canonicalFilePath()==path &&
            (directory?f.isDir():f.isFile()),"Missing, relocated or linked AYPLUG file");
    for(auto here=f.absolutePath();;){
        QFileInfo parent(here);
        require(!parent.isSymbolicLink() && !parent.isJunction(),"Linked AYPLUG parent");
        if(parent.isRoot())break;
        const auto up=parent.absolutePath();
        require(!up.isEmpty() && up!=here,"Invalid AYPLUG parent");
        here=up;
    }
}
QByteArray read(const QString& path,int limit){
    exactPath(path);QFile f(path);
    require(f.open(QIODevice::ReadOnly) && f.size()>0 && f.size()<=limit,"Unreadable or oversized AYPLUG file");
    auto bytes=f.read(limit+1);
    require(!bytes.isEmpty() && bytes.size()<=limit && bytes.size()==f.size() && f.atEnd() &&
            f.error()==QFileDevice::NoError,"Could not read complete AYPLUG file");
    return bytes;
}
void companion(Package& p){
    const QDir root(p.path);
    auto src=read(root.filePath("editor.json"),4096);
    const auto obj=QJsonDocument::fromJson(src).object();
    const QString file=obj["module"].toString(),art=obj["asset"].toString();
    const QString pin=obj["sha256"].toString(),artPin=obj["assetSha256"].toString();
    static const QRegularExpression module(R"(^[A-Za-z0-9_-]+\.(dll|so)\z)");
    static const QRegularExpression asset(R"(^resources/([A-Za-z0-9_-]+/){0,5}[A-Za-z0-9_-]+\.glb\z)");
    const bool artwork=obj.contains("asset") || obj.contains("assetSha256");
    require(obj.size()==(artwork?9:7) && obj["format"]=="ayeditor" && obj["abi"].toInt()==1 &&
            obj["id"]==p.id && obj["backend"]=="qt6-widgets" && obj["processorSha256"]==p.pin &&
            file!=p.module && module.match(file).hasMatch() && file.endsWith(".dll")==p.module.endsWith(".dll") &&
            (!artwork || asset.match(art).hasMatch()),"Unsupported editor metadata");
    verifiedFile(root.filePath(file),pin);
    if(artwork)verifiedFile(root.filePath(art),artPin);
    p.editor=file;p.editorPin=pin;p.asset=art;p.assetPin=artPin;
}
} // namespace
QByteArray verifiedFile(const QString& name,const QString& pin){
    auto bytes=read(name,32*1024*1024);
    require(pin.size()==64 && QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex()==pin.toLatin1(),
            "AYPLUG SHA-256 mismatch; rescan and verify the source");
    return bytes;
}
Package inspect(const QString& path,const QString& id,const QString& expected){
    exactPath(path,true);
    auto result=sdk::inspect(filePath(path));const auto& m=result.meta;
    const bool effect=id=="org.ayaori.neptunia";
    require(result.status==sdk::Status::ok && m.role==(effect?"effect":"instrument") && m.midi,
            "Missing or incompatible ABI2 MIDI instrument");
    require(m.id==id.toStdString() && m.sha256==expected.toStdString(),"AYPLUG identity changed; rescan first");
    Package p;p.path=path;p.id=id;p.pin=expected;p.module=QString::fromStdString(m.module);
    p.name=QString::fromStdString(m.name);p.version=QString::fromStdString(m.version);
    verifiedFile(QDir(path).filePath(p.module),p.pin);
    // An optional missing or invalid companion never confers execution rights.
    if(QFileInfo::exists(QDir(path).filePath("editor.json"))){
        try{companion(p);}catch(const std::runtime_error&){/* parameter editor only */}
    }
    return p;
}
struct Image {
    QString package;
#ifdef _WIN32
    // Do not write a DLL into %TEMP% or the system drive. Deny writers and
    // deletion while verifying/opening an explicitly approved local file.
    HANDLE handle=INVALID_HANDLE_VALUE;
    explicit Image(const Package& p):package(p.path){
        auto path=QDir(p.path).filePath(p.module).toStdWString();
        handle=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        require(handle!=INVALID_HANDLE_VALUE,"Cannot lock the approved AYPLUG binary for reading");
    }
    ~Image(){if(handle!=INVALID_HANDLE_VALUE)CloseHandle(handle);}
#else
    // Pin exactly the bytes to be loaded in a private directory. Never resolve
    // a second version of the same .so from a writable package between checks.
    QTemporaryDir directory;
    explicit Image(const Package& p){
        require(directory.isValid(),"Cannot stage AYPLUG in a private directory");
        package=directory.filePath(QFileInfo(p.path).fileName());
        require(QDir().mkdir(package),"Could not stage AYPLUG");
        auto put=[&](const QString& name,const QByteArray& data){
            QFile f(QDir(package).filePath(name));
            require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly) && f.write(data)==data.size() && f.flush(),
                    "Could not stage approved AYPLUG file");
        };
        put("manifest.json",read(QDir(p.path).filePath("manifest.json"),4096));
        put(p.module,verifiedFile(QDir(p.path).filePath(p.module),p.pin));
    }
#endif
};
void Program::checkInstallation() const{
    const Package actual=inspect(pkg.path,pkg.id,pkg.pin);
    require(!pkg.version.isEmpty() && pkg.version==actual.version,
            "Version not approved. Use Relink / review trust to confirm this installation.");
    require(pkg.module==actual.module && pkg.name==actual.name &&
            (pkg.editor.isEmpty() || actual==pkg),"AYPLUG changed while approval was pending");
}
Program::Program(const Package& approved):pkg(approved){
    checkInstallation();
    image=std::make_shared<Image>(pkg);
    module=std::make_shared<sdk::Module>(sdk::TrustedBuild{filePath(image->package),pkg.pin.toStdString()});
    const auto& api=module->api();
    require(module->metadata().id==pkg.id.toStdString() &&
            module->metadata().version==pkg.version.toStdString() &&
            api.role==(pkg.id=="org.ayaori.neptunia"?AY_EFFECT_V2:AY_INSTRUMENT_V2) &&
            (api.flags&AY_MIDI_V2),"Unsupported AYPLUG instrument");
}
bool Program::acceptsMedia() const noexcept {return module->api().flags&AY_MEDIA_V2;}
AyBinding Program::binding(const sdk::State& state,const std::string& bankKey) const{
    require(bankKey.empty() || acceptsMedia(),"This instrument does not have a media input");
    AyBinding b;b.id=module->metadata().id;b.binarySha=module->metadata().sha256;b.state=state;
    b.bankSha=bankKey;
    b.glide=(module->api().flags&AY_GLIDE_V2)!=0;
    if(const auto* k=module->keys()){b.firstKey=int(k->first);b.lastKey=int(k->last);}
    require(b.valid(),"Invalid AYPLUG instrument state");return b;
}
void Program::verify(const AyBinding& b) const{
    require(binding(b.state,b.bankSha)==b,"AYPLUG identity or note capabilities do not match this track");
}
void Program::restore(sdk::Instance& instance,const AyBinding& binding,const sdk::BankPtr& bank) const{
    verify(binding);
    require(bank ? binding.bankSha==bank->key() : binding.bankSha.empty(),
            "Media bank missing or different. Relink the original bank.");
    // Bank-first is essential: Kinu and NoRef validate the digest in load,
    // and binding a new Kinu patch resets its controls. An empty media slot
    // is valid (Kinu has a factory patch; Ivory/NoRef begin silent).
    if(bank)require(instance.bind(bank),"AYPLUG rejected the media bank");
    require(instance.load(binding.state),"AYPLUG rejected saved state");
}
uint32_t Result::read(int frame,uint8_t* out,uint32_t cap) const noexcept{
    auto it=std::upper_bound(meters.begin(),meters.end(),frame,
            [](int f,const Snapshot& m){return f<m.lastFrame;});
    if(it==meters.begin() || !out)return 0;
    --it;if(cap<it->count || it->count>it->bytes.size())return 0;
    std::memcpy(out,it->bytes.data(),it->count);return it->count;
}
std::optional<ControlInfo> parameterInfo(const AyParam& p,const AyBinding& binding,float value){
    if(!(p.flags&AY_AUTOMATE) || p.lanes || !p.id || !p.name || !(p.maximum>p.minimum) ||
       !std::isfinite(p.minimum) || !std::isfinite(p.maximum) ||
       !std::isfinite(value) || value<p.minimum || value>p.maximum)return {};
    int steps=0;
    if(p.flags&AY_DISCRETE){
        const double count=double(p.maximum)-p.minimum;
        if(std::trunc(p.minimum)!=p.minimum || std::trunc(p.maximum)!=p.maximum ||
           std::trunc(value)!=value || count>ControlScale)return {};
        steps=int(count);
    }
    ControlInfo result{p.name,"",binding.id+":"+binding.binarySha,p.minimum,p.maximum,value,steps};
    if(!result.valid())return {};
    return result;
}
Events sequence(const Song& song,int track,const ClockMap& clock){
    Events events;uint32_t serial=0;
    auto add=[&](int at,uint32_t kind,int pitch,float velocity=0,int duration=0){
        require(events.size()<1024*1024,"AYPLUG sequence exceeds the event budget");
        events.push_back({uint32_t(at),kind,0,serial,uint32_t(duration),float(pitch),velocity,0});
    };
    const auto& source=song.tracks[track].ay;
    int tailBpm=clock.bpm;
    if(!clock.boundaries.empty())if(const auto tempo=song.envelope(Tempo))
        tailBpm=tempo->keys.back().value;
    // An uncut target may extend past the clock. Continue the last BPM
    // without extending the actual render or indexing beyond the song.
    const auto fullFrame=[&](int tick)->int64_t{
        if(tick<=clock.endTick)return clock.frame(tick);
        if(clock.boundaries.empty())
            return (int64_t(tick)*clock.rate*60+clock.bpm*PPQ/2)/(clock.bpm*PPQ);
        const double edge=clock.boundaries.back().at(clock.endTick,clock.rate);
        return std::llround(edge+double(tick-clock.endTick)*clock.rate*60/(tailBpm*PPQ));
    };
    // Keep old attached notes' established boundary behaviour. Only
    // shortened bends have to query the raw score for a matching anchor.
    std::unordered_map<int,const Note*> attached;
    bool indexed=false;
    const auto legacy=[&](int id,int offset){
        if(!indexed){
            for(const auto& clip:song.tracks[track].clips)
                for(const auto& note:clip.notes)if(!note.slides.empty())attached.emplace(note.id,&note);
            indexed=true;
        }
        auto it=attached.find(id);
        if(it==attached.end())return false;
        const auto& old=it->second->slides;
        return std::any_of(old.begin(),old.end(),[&](const auto& g){return g.offset==offset;});
    };
    forEachPlacedNote(song,track,[&](const Note& n,int tick,int length){
        ++serial; // source id may repeat; an ABI voice always belongs to a placement
        const int start=clock.frame(tick),end=clock.frame(tick+length);
        add(start,AY_ON,n.pitch,n.velocity/127.f);
        for(const auto& g:n.slides)if(g.offset<length && g.pitch>=0){
            const int from=clock.frame(tick+g.offset);
            const int span=std::min(length-g.offset,g.length);
            int duration=clock.frame(tick+g.offset+span)-from;
            // The original target may reach beyond the source, note or
            // end of song. The clock stops there; never accelerate a bend
            // to fit. AY_OFF terminates this particular placement voice.
            if(span<g.length && !legacy(n.id,g.offset)){
                const auto frames=fullFrame(tick+g.offset+g.length)-from;
                require(frames>0 && frames<=INT32_MAX,"Slide duration outside the AYPLUG clock");
                duration=int(frames);
            }
            if(duration>0)add(from,AY_GLIDE,g.pitch,0,duration);
        }
        add(end,AY_OFF,n.pitch);
    });
    pluginControlPoints(song,track,DeviceKind::AyInstrument,clock,
        [&](const ControlKey& k,const ControlInfo&,int frame,double v,bool){
            require(events.size()<1024*1024,"AYPLUG sequence exceeds the event budget");
            events.push_back({uint32_t(frame),AY_PARAMETER,AY_GLOBAL,k.parameter,0,float(v),0,0});
        });
    auto order=[&](const AyEvent& e){
        if(e.kind==AY_OFF)return 0;
        if(e.kind==AY_PARAMETER)return 1;
        if(e.kind==AY_GLIDE)return 4;
        return source.command(int(e.value))?2:3;
    };
    std::stable_sort(events.begin(),events.end(),[&](const AyEvent& a,const AyEvent& b){
        if(a.frame!=b.frame)return a.frame<b.frame;
        const int x=order(a),y=order(b);
        if(x!=y)return x<y;
        if(x==1)return a.id<b.id;
        return x==2 && a.value<b.value;
    });
    return events;
}
Result synthesize(const Program& program,const AyBinding& binding,int rate,int frames,Events events,
                  bool meters,const Stop& stop,const sdk::BankPtr& bank,
                  uint32_t programParameter,int programValue){
    sdk::Instance synth(*program.module,uint32_t(rate));
    program.restore(synth,binding,bank);
    if(programParameter)require(synth.set(programParameter,float(programValue)),"Program unavailable in this bank");
    synth.reset();
    Result result;auto stem=std::make_shared<AyStem>();stem->rate=rate;stem->frames=frames;
    static_assert(AY_MAX_BLOCK==AyStem::Block);
    size_t cursor=0;
    // Keep at most ~90 Hz of complete end-of-block telemetry, independent of
    // sample rate. Quality of sample-accurate sound never depends on the UI.
    const bool capture=meters && program.module->telemetry();
    // Distribute the bounded UI cache across the whole arrangement,
    // including distant notes after a very long rest.
    const int stride=std::max({1,rate/90,frames/65535+1});
    int nextSnapshot=0;
    for(int pos=0;pos<frames;pos+=AyStem::Block){
        if(stop && stop->load(std::memory_order_relaxed))throw std::runtime_error("AYPLUG render cancelled");
        const int count=std::min(frames-pos,AyStem::Block);
        AyStem::Chunk chunk{pos/AyStem::Block,{}};
        // ABI2 bounds both frames and events. Split a dense block before
        // a timestamp, never inside a group sharing one sample offset.
        for(int at=pos;at<pos+count;){
            int end=pos+count;
            if(events.size()-cursor>AY_MAX_EVENTS)
                end=int(std::min(uint32_t(end),events[cursor+AY_MAX_EVENTS].frame));
            require(end>at,"Too many simultaneous AYPLUG events on one sample");
            const size_t start=cursor;
            while(cursor<events.size() && events[cursor].frame<uint32_t(end)){
                events[cursor].frame-=uint32_t(at);++cursor;
            }
            AyBlockV2 block{sizeof(AyBlockV2),uint32_t(end-at),uint64_t(at),nullptr,
                            chunk.pcm.data()+2*(at-pos),cursor>start?&events[start]:nullptr,
                            uint32_t(cursor-start),0};
            require(synth.process(block)==AY_OK,"AYPLUG could not render this block");
            at=end;
        }
        if(capture && pos+count>=nextSnapshot && result.meters.size()<65536){
            Snapshot s;s.lastFrame=pos+count;s.count=synth.capture(s.bytes);
            if(s.count)result.meters.push_back(s);
            nextSnapshot=pos+count+stride;
        }
        if(std::any_of(chunk.pcm.begin(),chunk.pcm.end(),[](float v){return v!=0.f;})){
            require(stem->chunks.size()<65536,"AYPLUG track exceeds the 128 MiB audio cache; shorten it or print to WAV");
            stem->chunks.push_back(chunk);
        }
    }
    result.stem=std::move(stem);return result;
}
Result render(const Program& program,const Song& song,int track,int rate,int minimumTicks,bool meters,const Stop& stop,const sdk::BankPtr& bank){
    require(track>=0 && track<MaxTracks && song.tracks[track].ay.binding && song.valid() &&
            rate>=8000 && rate<=192000 && minimumTicks>=0 && minimumTicks<=MaxSongTicks,"Invalid AYPLUG render request");
    const auto& b=*song.tracks[track].ay.binding;
    program.verify(b);
    const auto& api=program.module->api();
    for(const auto& clip:song.automation){
        const auto& k=clip.target.key;
        if(k.orphan || k.device!=DeviceKind::AyInstrument || k.bus()!=track)continue;
        const AyParam* parameter=nullptr;
        for(uint32_t i=0;i<api.parameter_count;++i)
            if(api.parameters[i].id==k.parameter){parameter=api.parameters+i;break;}
        require(parameter,"AYPLUG parameter no longer exists");
        const auto info=parameterInfo(*parameter,b,float(clip.info.initial));
        require(info && info->minimum==clip.info.minimum && info->maximum==clip.info.maximum &&
                info->steps==clip.info.steps && info->name==clip.info.name && info->unit==clip.info.unit,
                "AYPLUG parameter is not automatable or its range changed");
    }
    const int end=std::max(minimumTicks,song.endTick());
    const auto clock=timeline(song,rate,end);
    return synthesize(program,*song.tracks[track].ay.binding,rate,clock.frame(end),sequence(song,track,clock),meters,stop,bank);
}
} // namespace ui::native
