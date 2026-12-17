// SPDX-License-Identifier: GPL-3.0-only
#include "codec.hpp"
#include "../../sample_codec.hpp"
#include <sstream>
#include "factory_bank.hpp"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>

namespace ayaori::devices {
namespace fs = std::filesystem;
namespace {
void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid device settings");
}

const SoundFont::Ptr& factory() {
    static const auto bank = SoundFont::parse(factoryBank());
    return bank;
}
std::string identifier(const SoundFont::Ptr& font) {
    if (!font) return "";
    return font->digest() == factory()->digest() ? "studies-1" : font->digest();
}
fs::path location(const fs::path& project, std::string_view digest) {
    require(digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == digest.npos);
    auto path = project.parent_path() / ("ayaori-" + std::string(digest) + ".sf2");
    require(path != project);
    return path;
}
SoundFont::Ptr external(const fs::path& path, std::string_view digest) {
    if (!fs::is_regular_file(fs::symlink_status(path)))
        throw std::runtime_error("Missing or linked sound bank: " + path.filename().string());
    auto bank = SoundFont::load(path);
    if (bank->digest() != digest)
        throw std::runtime_error("Sound bank content changed: " + path.filename().string());
    return bank;
}

struct Writer {
    std::string out;
    bool folder=false;
    void token(std::string_view text) { out += text; }
    void field(int n) { out += std::to_string(n); }
    void field(const std::string& label) {
        constexpr std::string_view digits="0123456789abcdef";
        token("\"");
        for(unsigned char c:label){out+=digits[c>>4];out+=digits[c&15];}
        token("\"");
    }
    void field(Filter type) { field(int(type)); }
    void field(const SamplePtr& audio) {
        if(!audio){token("null");return;}
        token("[");field(audio->rate);token(",");field(audio->channels);token(",\"");
        std::ostringstream bytes;bytes.exceptions(std::ios::badbit|std::ios::failbit);
        ayaori::codec::writePcm(bytes,*audio);token(bytes.view());token("\"]");
    }
    void field(const SoundFont::Ptr& font) {
        const auto id=identifier(font);
        token("\""); if(folder && id.size()==64)token("@"); token(id); token("\"");
    }
};
struct Reader {
    std::string_view& in;
    const fs::path* project;
    std::map<std::string,SoundFont::Ptr> cache;
    std::string pendingFont;
    void space() { in.remove_prefix(std::min(in.size(),in.find_first_not_of(" \n\t\r"))); }
    void token(std::string_view text) {
        space(); require(in.starts_with(text)); in.remove_prefix(text.size());
    }
    void field(int& n) {
        space();
        require(!in.empty());
        auto [p, ec] = std::from_chars(in.data(),in.data()+in.size(),n);
        require(ec == std::errc{} && (in.front() != '0' || p == in.data()+1) && !in.starts_with("-0"));
        in.remove_prefix(p-in.data());
    }
    void field(std::string& label) {
        token("\"");
        const auto size=in.find('"');
        require(size<=384 && size%2==0);
        auto digit=[](char c){const auto i=std::string_view("0123456789abcdef").find(c);require(i<16);return i;};
        for(size_t i=0;i<size;i+=2)label+=char(16*digit(in[i])+digit(in[i+1]));
        in.remove_prefix(size);token("\"");
    }
    void field(bool& b) {
        int n; field(n); require(n == 0 || n == 1); b = n != 0;
    }
    void field(Filter& type) { int n; field(n); type = Filter(n); }
    void field(SamplePtr& audio) {
        space();
        if(in.starts_with("null")){token("null");audio.reset();return;}
        int sampleRate,channels;
        token("[");field(sampleRate);token(",");field(channels);token(",\"");
        const auto n=in.find('"');require(n!=in.npos);
        audio=ayaori::codec::readPcm(sampleRate,channels,in.substr(0,n));
        in.remove_prefix(n);token("\"]");
    }
    void field(SoundFont::Ptr& font) {
        token("\"");
        const auto end = in.find('"');
        require(end <= 65);
        const std::string id(in.substr(0,end));
        in.remove_prefix(end+1);
        if (id.empty()) font.reset();
        else if (id == "studies-1") font = factory();
        else if(id.size()==65 && id.front()=='@')pendingFont=id.substr(1);
        else {
            if (!project) throw std::runtime_error("Open the project from disk to load external banks");
            auto& ptr = cache[id];
            if (!ptr) ptr = external(location(*project,id), id);
            font = ptr;
        }
    }
};

// One traversal defines both directions. Each block has a fixed length and
// parameter order. Tag names keep diffs readable without loading a DAW.
template<class IO, class T, class... Fields>
void row(IO& io, T& head, Fields&... fields) {
    io.token("["); io.field(head);
    ((io.token(","), io.field(fields)), ...);
    io.token("]");
}

template<class IO, class Config>
void instruments(IO& io, Config& state,int tracks,bool routing=false) {
    io.token("{\"instruments\":[");
    for (int i=0;i<tracks;++i) {
        if (i) io.token(",");
        auto& p=state.instruments[i];
        if(routing)row(io,p.enabled,p.font,p.bank,p.program,p.levelDb10,p.midiPort);
        else row(io,p.enabled,p.font,p.bank,p.program,p.levelDb10);
        if constexpr(std::is_same_v<IO,Reader>){
            if(!io.pendingFont.empty()){
                p.font=SoundFont::unavailable(io.pendingFont,p.bank,p.program);
                io.pendingFont.clear();
            }
        }
    }
}

template<class IO, class P>
void parameters(IO& io,P& p,int schema=4) {
    using T=std::remove_cvref_t<P>;
    if constexpr (std::is_same_v<T,Utility>) row(io,p.enabled,p.mono,p.gainDb10,p.balance,p.width);
    else if constexpr (std::is_same_v<T,Equalizer>) {
        io.token("["); io.field(p.enabled);
        for (auto& f:p.bands) {
            io.token(","); row(io,f.type,f.hz,f.gainDb10,f.q100);
        }
        io.token("]");
    } else if constexpr (std::is_same_v<T,Delay>)
        row(io,p.enabled,p.sync,p.pingPong,p.ms,p.ticks,p.dry,p.wet,p.feedback);
    else if constexpr (std::is_same_v<T,Reverb>)
        row(io,p.enabled,p.preMs,p.decayMs,p.damping,p.mix);
    else if constexpr (std::is_same_v<T,Compressor>)
        row(io,p.enabled,p.thresholdDb10,p.ratio10,p.attackMs10,p.releaseMs,p.kneeDb10,p.makeupDb10);
    else if constexpr (std::is_same_v<T,Neptunia>) {
        if(schema>=13)
            row(io,p.enabled,p.transposeCents,p.formantCents,p.correction,p.speedMs,p.glideMs,
                p.chromatic,p.port,p.tonic,p.scale);
        else
            row(io,p.enabled,p.transposeCents,p.formantCents,p.correction,p.speedMs,p.glideMs,p.chromatic,p.port);
    } else {
        static_assert(std::is_same_v<T,Limiter>);
        row(io,p.enabled,p.inputDb10,p.ceilingDb10,p.releaseMs);
    }
}

void migrate4(Reader& io, State& state) {
    constexpr int tracks = LegacyTracks;
    instruments(io,state,tracks);
    // Keep every enabled or customized insert in the exact former order.
    // Untouched bypass defaults were placeholders, not user instances.
    auto take=[&](FxBus& bus,auto p) {
        auto placeholder=decltype(p){};
        // Defaults are part of the old wire contract. Never turn its
        // untouched delay placeholders into inserts when presets change.
        if constexpr (std::is_same_v<decltype(p),Delay>) {
            placeholder.dry=100; placeholder.wet=24;
        }
        parameters(io,p);
        require(p.valid());
        if (p!=placeholder) require(bus.append(p)!=0);
    };
    io.token("],\"buses\":[");
    for (int i=0;i<=tracks;++i) {
        if (i) io.token(",");
        auto& bus=state.bus[i==tracks ? Master : i];
        io.token("{\"utility\":"); take(bus,Utility{});
        io.token(",\"eq\":"); take(bus,Equalizer{});
        io.token(",\"delay\":"); take(bus,Delay{});
        io.token(",\"room\":"); take(bus,Reverb{});
        io.token(",\"comp\":"); take(bus,Compressor{});
        io.token("}");
    }
    io.token("],\"limiter\":"); take(state.bus[Master],Limiter{});
    io.token("}");
}

template<class IO,class P>
void synthKnobs(IO& io,P& p){
    row(io,p.morphA,p.tuneA,p.morphB,p.tuneB,p.fineB,p.blend,p.attack,p.decay,
        p.sustain,p.release,p.cutoff,p.edge,p.sweep,p.rate100,p.depth,p.spread);
}
template<class IO,class P>
void layers(IO& io,P& p){
    io.token("[");io.field(p.fineA);
    for(auto& src:p.osc){
        io.token(",");
        row(io,src.sample,src.tracking,src.loop,src.gain,src.pan,src.root,src.first,
            src.last,src.loopIn,src.loopOut,src.fadeMs,src.audio);
    }
    io.token(",[");
    for(int i=0;i<KinuMacros;++i){if(i)io.token(",");io.field(p.macro[i]);}
    io.token("]");
    for(auto& r:p.routes){io.token(",");row(io,r.from,r.to,r.amount,r.enabled);}
    auto& fx=p.fx;
    io.token(",[");io.field(fx.next);io.token(",");io.field(fx.count);
    require(fx.count>=0&&fx.count<=KinuFx::capacity);
    for(int i=0;i<fx.count;++i){
        auto& slot=fx.slotsByOrder[i];auto& u=slot.params;
        io.token(",");row(io,slot.id,slot.type,slot.mix,slot.enabled,u[0],u[1],u[2],u[3]);
    }
    io.token("]");require(fx.valid());
    io.token("]");
}
template<class IO,class I>
void onePatch(IO& io,I& instrument){
    io.token("{\"kinu\":1,\"level\":");io.field(instrument.levelDb10);
    io.token(",\"knobs\":");synthKnobs(io,*instrument.kinu);
    io.token(",\"layers\":");layers(io,*instrument.kinu);io.token("}");
}

template<class IO, class Config>
void orderedRack(IO& io, Config& state,int schema,int tracks) {
    instruments(io,state,tracks,schema>=12);
    io.token("],\"chains\":[");
    for (int i=0;i<=tracks+(schema==16 ? MaxBuses : 0);++i) {
        if (i) io.token(",");
        auto& bus=state.bus[i==tracks ? Master : i];
        io.token("["); io.field(bus.nextId); io.token(","); io.field(bus.count);
        require(bus.count>=0 && bus.count<=MaxFx);
        for (int j=0;j<bus.count;++j) {
            auto& item=bus.entries[j];
            io.token(",["); io.field(item.id); io.token(",\"");
            if constexpr (std::is_same_v<IO,Reader>) {
                const auto n=io.in.find('"');
                require(n<=32);
                const auto* entry=describeFx(io.in.substr(0,n));
                require(entry && (entry->type!=Fx::Neptunia || schema>=12));
                item.settings=entry->make();
                io.in.remove_prefix(n);
            } else io.token(describeFx(item.type())->key);
            io.token("\","); io.field(item.mix); io.token(",");
            std::visit([&](auto& p){parameters(io,p,schema);},item.settings);
            io.token("]");
        }
        // Old projects (and all dense chains) have no trailing layout.
        // Never synthesize DSP slots or ids to represent a visual gap.
        if constexpr(std::is_same_v<IO,Reader>){
            io.space();
            if(io.in.starts_with(",")){
                io.token(",{\"slotMask\":");io.field(bus.slotMask);io.token("}");
                require(bus.slotMask>0);
            }
        }else if(bus.slotMask){
            io.token(",{\"slotMask\":");io.field(bus.slotMask);io.token("}");
        }
        io.token("]");
        require(bus.valid());
    }
    if(schema>=7){
        io.token("],\"kinu\":[");
        for(int i=0;i<tracks;++i){
            if(i)io.token(",");
            auto& opt=state.instruments[i].kinu;
            if constexpr(std::is_same_v<IO,Reader>){
                io.space();
                if(!io.in.starts_with("null"))opt.emplace();
            }
            if(!opt){io.token("null");continue;}
            synthKnobs(io,*opt);
        }
        require(schema>=12 || state.hasKinu());
        if(schema>=8){
            io.token("],\"layers\":[");
            for(int i=0;i<tracks;++i){
                if(i)io.token(",");
                auto& opt=state.instruments[i].kinu;
                if(opt)layers(io,*opt);
                else io.token("null");
            }
        }
    }
    if(schema==16){
        io.token("],\"groups\":[");
        bool comma=false;
        for(auto& group:state.routing.groups){
            if(comma)io.token(",");
            comma=true;
            row(io,group.name,group.gain,group.mute,group.pinned,group.pan);
        }
        io.token("],\"masterPan\":");io.field(state.routing.masterPan);
        io.token(",\"outputs\":[");
        for(int i=0;i<BusCount;++i){
            if(i)io.token(",");
            io.field(state.routing.outputs[i]);
        }
    }
    io.token("]}");
}
} // namespace

std::string encodePatch(const Instrument& instrument){
    require(instrument.valid()&&instrument.kinu);
    Writer writer;
    onePatch(writer,instrument);
    require(writer.out.size()<=MaxPatchBytes);
    return std::move(writer.out);
}
Instrument decodePatch(std::string_view in){
    require(in.size()<=MaxPatchBytes);
    Reader reader{in,nullptr,{}};
    Instrument result;result.enabled=true;result.kinu.emplace();
    onePatch(reader,result);reader.space();
    require(in.empty()&&result.valid());return result;
}
std::string encodeRack(const State& state,bool extended,int tracks,bool folder) {
    Writer writer;writer.folder=folder;
    require(state.valid() && (tracks==LegacyTracks || tracks==MaxTracks));
    for(int t=tracks;t<Master;++t)
        require(state.instruments[t]==Instrument{} && state.bus[t]==FxBus{});
    const bool routed=state.hasMidiRouting();
    require((!routed && !state.hasRouting()) || tracks==MaxTracks);
    orderedRack(writer,state,state.hasRouting()?16:routed?(state.hasVoiceKey()?13:12):(extended||state.hasExtendedKinu())?8:state.hasKinu()?7:6,tracks);
    return std::move(writer.out);
}

State decodeRack(std::string_view& in, const fs::path* project, int schema,int tracks) {
    require(tracks==LegacyTracks || (tracks==MaxTracks && schema!=4));
    State state;
    Reader reader{in,project,{}};
    if (schema==4) migrate4(reader,state);
    else {
        require((schema>=6 && schema<=8) || ((schema==12 || schema==13 || schema==16) && tracks==MaxTracks));
        orderedRack(reader,state,schema,tracks);
        require((schema==16)==state.hasRouting());
        if(schema!=16){
            require((schema>=12)==state.hasMidiRouting());
            require((schema==13)==state.hasVoiceKey());
        }
    }
    require(state.valid());
    return state;
}

void saveBanks(const State& state, const fs::path& project) {
    // Layering one large SoundFont across 16 channels must not reopen and
    // hash the same companion file 16 times. Revalidate on every new save.
    std::set<std::string> seen;
    for (auto& instrument : state.instruments) {
        const auto id = identifier(instrument.font);
        if (id.empty() || id == "studies-1" || !seen.insert(id).second) continue;
        const auto path = location(project,id);
        if (fs::exists(fs::symlink_status(path))) {
            // Existing assets are immutable; never truncate even a damaged file.
            (void)external(path,id);
            continue;
        }
#ifdef _WIN32
        auto* out = _wfopen(path.c_str(), L"wbx");
#else
        auto* out = std::fopen(path.c_str(), "wbx");
#endif
        if (!out) throw std::runtime_error("Cannot create sound bank beside the project");
        auto bytes = instrument.font->bytes();
        const size_t n = std::fwrite(bytes.data(), 1, bytes.size(), out);
        if (std::fclose(out) != 0 || n != bytes.size()) {
            std::error_code ec;
            fs::remove(path, ec);
            throw std::runtime_error("Cannot save sound bank beside the project");
        }
    }
}
} // namespace ayaori::devices
