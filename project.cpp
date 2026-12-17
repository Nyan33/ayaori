// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "atomic_file.hpp"
#include "sample_codec.hpp"
#include "audio_codec.hpp"
#include "audio_lane_codec.hpp"
#include "control_codec.hpp"
#include "project_info_codec.hpp"
#include "project_storage_codec.hpp"
#include "project_assets_codec.hpp"
#include "src/devices/codec.hpp"
#include <map>
#include <span>
#include <charconv>
#include <fstream>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ayaori {
namespace fs = std::filesystem;
static void check(bool ok) {
    if (!ok) throw std::runtime_error("Invalid or unsupported Ayaori project");
}
// A deliberately narrow JSON profile: canonical key order; arrays of integers.
// v3 embeds canonical PCM. The device formats accept only a fixed factory
// bank or digest-addressed, verified companion files beside the manifest.
// v8 permits two oscillator samples per instrument as well as a track
// source: (3 + 2 * 3) * MaxPcmSamples * 2 * 4/3 + JSON overhead.
static constexpr size_t LegacyMax = 24 * 1024 * 1024;
static constexpr size_t HybridMax = 72 * 1024 * 1024;
// v10: up to 48 inline PCM sources, 32 bounded plug-in states and metadata.
// A wider schema must not weaken the earlier formats' parsing limits.
static constexpr size_t MaxProject = 384 * 1024 * 1024;
static constexpr int wireTracks(int version) { return version >= 10 ? MaxTracks : LegacyTracks; }
// V14 extends the note/source address only, not the rack. Preserve
// byte-compatible legacy documents whenever the additional range isn't used.
// Called on validated Songs, so these additions cannot overflow.
static bool widePiano(const Song& s) {
    for(const auto& row:s.tracks)for(int slot=0;slot<2;++slot){
        const auto& clip=row.clips[slot];
        if(row.placements[slot].source>ClipTicks || clip.notes.size()>LegacyMaxNotes)return true;
        for(const auto& n:clip.notes){
            if(n.pitch<24 || n.pitch>95 || n.tick+n.length>ClipTicks)return true;
            for(const auto& g:n.slides)if(g.pitch>=0 && (g.pitch<24 || g.pitch>95))return true;
        }
    }
    return false;
}
// Keep the exact older wire unless at least one clip actually needs v18.
static bool requiresV18(const Song& song){
    // A non-dense rack is an extended wire. Reject it in older files;
    // a v17 reader must never silently collapse gaps in the mixer.
    for(const auto& bus:song.rack.bus)if(bus.slotMask)return true;
    auto fine=[](const auto& clip){
        for(const auto& n:clip.notes){
            if(n.tick%Step || n.length%Step)return true;
            for(const auto& slide:n.slides)if(slide.offset%Step || slide.length%Step)return true;
        }
        return false;
    };
    for(const auto& track:song.tracks)for(const auto& clip:track.clips)if(fine(clip))return true;
    for(const auto& pattern:song.retainedPatterns)if(fine(pattern.clip))return true;
    for(const auto* curves:{&song.automation,&song.retainedAutomation})
        for(const auto& clip:*curves)for(const auto& key:clip.keys)if(key.tension)return true;
    return false;
}
std::string encode(const Song& s) {
    check(s.valid());
    std::ostringstream o;
    o.exceptions(std::ios::badbit|std::ios::failbit);
    o.imbue(std::locale::classic());
    bool extended=s.master!=100 || s.meter!=Meter{} || std::any_of(s.tracks.begin(),s.tracks.end(),[](auto& t){return t.balance!=50 || bool(t.sample.data) || t.placements!=std::array<Placement,2>{};});
    bool hasSlides = false, hasInitialMix = false;
    for (const auto& t : s.tracks)
        for (const auto& c : t.clips)
            for (const auto& n : c.notes) {
                hasSlides |= !n.slides.empty();
                hasInitialMix |= (n.fine || n.pan);
            }
    const bool external=std::any_of(s.tracks.begin(),s.tracks.end(),
        [](const Track& t){return bool(t.external.binding || t.externalFx.source.binding);});
    // Schema 10 had an implicit eight-bar horizon and a non-empty loop.
    // Preserve all older wires when no dynamic arrangement feature is used.
    const bool routed=s.rack.hasMidiRouting();
    const bool piano=widePiano(s);
    const bool native=std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){return bool(t.ay.binding);});
    const bool routing=s.rack.hasRouting();
    bool noteGroups=false;
    for(const auto& track:s.tracks)for(const auto& clip:track.clips)
        for(const auto& n:clip.notes)noteGroups|=n.colorGroup || n.slideNote;
    const bool automationBindings=hasControlBindings(s);
    const bool nativeMedia=std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){
        return t.ay.binding && !t.ay.binding->bankSha.empty();
    });
    bool nativeFx=false;
    for(const auto& bus:s.rack.bus)for(int j=0;j<bus.count;++j)
        if(const auto* fx=std::get_if<devices::Neptunia>(&bus.entries[j].settings);fx && !fx->binarySha.empty())
            nativeFx=true;
    const AudioReferences media(s);
    const bool audioLanes=audioLanesNeeded(s);
    const bool extendedWire=s.overrideLoopDefault || requiresV18(s);
    const bool extensions=extendedWire || noteGroups || automationBindings || nativeMedia || nativeFx ||
        !s.info.empty() || media.needed || audioLanes || s.storage.folder || assets::needed(s);
    const bool wide=extensions || routing || native || piano || routed || s.minimumTicks!=SongTicks || s.cycle.end>SongTicks ||
        s.cycle==Cycle{0,SongTicks} || s.endTick()>SongTicks ||
        s.meter.points.back().tick>=SongTicks ||
        std::any_of(s.tracks.begin(),s.tracks.end(),[](const auto& t){
            for(int i=0;i<2;++i)
                if(t.placements[i].first!=-1 || t.end(i)>SongTicks)return true;
            return false;
        });
    const bool playlist=wide || s.cycle!=Cycle{} || s.scaleRoot || s.scaleMode || s.scaleSnap ||
        std::any_of(s.tracks.begin(),s.tracks.begin()+LegacyTracks,[](const auto& track){
            return !track.active || !track.name.empty() || track.generator!=-1;
        }) || std::any_of(s.tracks.begin()+LegacyTracks,s.tracks.end(),[](const auto& t){return t.active;}) || std::any_of(s.automation.begin(),s.automation.end(),[](const auto& clip){
            return clip.first || clip.end!=SongTicks || clip.lane!=-1;
        });
    extended|=external || playlist;
    const bool devicesPresent = playlist || external || hasInitialMix || hasSlides || s.rack != devices::State{};
    // v5 is the explicit combination. Never reinterpret v3 or v6 or
    // force projects using only one extension into the combined format.
    // Kinu rows extend the combined payload. Do not bump unrelated files.
    extended|=s.rack.hasKinu();
    const bool hybrid=s.rack.hasExtendedKinu() || std::any_of(s.automation.begin(),s.automation.end(),
        [](const auto& clip){return isMacro(clip.target.param);});
    const int version = s.overrideLoopDefault ? 19 : extendedWire ? 18 : extensions ? 17 : routing ? 16 : native ? 15 : piano ? 14 : routed ? (s.rack.hasVoiceKey()?13:12) : wide ? 11 : playlist ? 10 : external ? 9 : hybrid ? 8 : s.rack.hasKinu() ? 7 : devicesPresent ? (extended ? 5 : 6) : (extended ? 3 : 2);
    const int count=wireTracks(version);
    const auto tracks=std::span(s.tracks).first(count);
    auto first=s.meter.points.front();
    o << "{\"schema\":" << version << ",\"ppq\":960,\"meter\":[" << first.numerator
      << ',' << first.denominator << "],\"bpm\":" << s.bpm
      << ",\"nextId\":" << s.nextId << ",\"tracks\":[";
    int id = 0;
    for (auto& t : tracks) {
        if (id) o << ',';
        o << "\n{\"id\":" << ++id << ",\"gain\":" << t.gain << ",\"mute\":" << int(t.mute)
          << ",\"clips\":[";
        int start = 0;
        for (auto& c : t.clips) {
            if (start) o << ',';
            o << "{\"id\":" << c.id << ",\"start\":" << start << ",\"notes\":[";
            bool comma = false;
            for (auto& n : c.notes) {
                if (comma) o << ',';
                o << '[' << n.id << ',' << n.tick << ',' << n.length << ',' << n.pitch << ',' << n.velocity;
                if (n.fine || n.pan) o << ',' << n.fine << ',' << n.pan;
                o << ']';
                comma = true;
            }
            o << "]}";
            start += ClipTicks;
        }
        o << "]}";
    }
    o << "],\"automation\":[";
    bool next=false;
    for (auto& a : s.automation) {
        if (next) o << ',';
        next=true;
        o << '[' << a.id << ',' << int(a.target.param) << ',' << a.target.owner << ",[";
        bool comma=false;
        for (auto& k : a.keys) {
            if (comma) o << ',';
            comma=true;
            o << '[' << k.tick << ',' << k.value << ',' << int(k.hold);
            if(extendedWire)o << ',' << k.tension;
            o << ']';
        }
        o << "]]";
    }
    if(extended){
        o << "],\"samples\":[";
        bool comma=false;
        for(int i=0;i<count;i++){
            const auto& slot=s.tracks[i].sample;
            if(!slot.data || media.owner[i]!=i)continue;
            if(comma)o << ',';
            comma=true;
            o << '[' << i+1 << ',' << slot.rootKey << ',' << slot.data->rate << ',' << slot.data->channels << ",\"";
            codec::writeSource(o,*slot.data,s.storage.folder);
            o << "\"]";
        }
        o << "],\"signatures\":[";
        for(size_t i=1;i<s.meter.points.size();++i){
            if(i!=1)o << ',';
            const auto& m=s.meter.points[i];
            o << '[' << m.tick << ',' << m.numerator << ',' << m.denominator << ']';
        }
        o << "],\"balance\":[";
        for(auto& track:tracks)o << track.balance << ',';
        o << s.master;
        bool first=true;
        for(int t=0;t<count;++t)for(int slot=0;slot<2;++slot){
            auto p=s.tracks[t].placements[slot];
            if(p==Placement{})continue;
            o << (first?"],\"placements\":[":",");first=false;
            o << '[' << t+1 << ',' << slot << ',' << p.source << ',' << p.length;
            if(wide)o << ',' << p.first+1;
            o << ']';
        }
    }
    o << "]";
    if(version>=9)o << ",\"rackSchema\":" << (routing?16:routed?(s.rack.hasVoiceKey()?13:12):s.rack.hasKinu()?8:6);
    if (devicesPresent) o << ",\"rack\":" << devices::encodeRack(s.rack,hybrid || (version>=9 && s.rack.hasKinu()),count,s.storage.folder);
    if (hasSlides) {
        o << ",\"slides\":[";
        bool comma = false;
        for (const auto& t : s.tracks) for (const auto& c : t.clips) {
            for (const auto& n : c.notes) for (const auto& g : n.slides) {
                if (comma) o << ',';
                comma = true;
                o << '[' << n.id << ',' << g.offset << ',' << g.length << ',';
                if (g.pitch == -1) o << "null"; else o << g.pitch;
                if (g.fine || g.pan || g.volume) {
                    for (auto v : {g.fine,g.pan,g.volume}) {
                        o << ',';
                        if (v) o << *v; else o << "null";
                    }
                }
                o << ']';
            }
        }
        o << ']';
    }
    if(version>=9)for(int fx=0;fx<2;++fx) {
        o << (fx?",\"vst3fx\":[":",\"vst3\":[");
        bool comma=false;
        for(std::size_t track=0;track<tracks.size();++track) {
            const auto& t=s.tracks[track];
            const auto& b=fx?t.externalFx.source.binding:t.external.binding;
            if(!b)continue;
            if(comma)o << ',';
            comma=true;
            o << '[' << track+1 << ",\"" << b->classId << "\",\"" << b->binarySha << "\",\"";
            constexpr std::string_view digits="0123456789abcdef";
            for(const auto byte:b->state)o << digits[byte>>4] << digits[byte&15];
            o << '\"';
            if(fx)o << ',' << t.externalFx.mix << ',' << int(t.externalFx.bypass);
            o << ']';
        }
        o << ']';
    }
    if(version>=15){
        o << ",\"ayplug\":[";
        bool comma=false;
        for(size_t t=0;t<tracks.size();++t)if(const auto& b=tracks[t].ay.binding){
            if(comma)o << ',';
            comma=true;
            o << '[' << t+1 << ",\"" << b->id << "\",\"" << b->binarySha << "\","
              << int(b->glide) << ',' << b->firstKey+1 << ',' << b->lastKey+1 << ",\"";
            constexpr std::string_view digits="0123456789abcdef";
            for(const auto byte:b->state)o << digits[byte>>4] << digits[byte&15];
            o << "\"]";
        }
        o << ']';
    }
    if(playlist){
        o << ",\"playlist\":{\"cycle\":[" << s.cycle.first << ',' << (wide?s.cycle.end:s.loopRange().end) << "],\"channels\":[";
        for(size_t i=0;i<tracks.size();++i){
            const auto& t=s.tracks[i];
            if(i)o << ',';
            o << '[' << int(t.active) << ",\"";
            constexpr std::string_view digits="0123456789abcdef";
            for(unsigned char c:t.name)o << digits[c>>4] << digits[c&15];
            o << "\"," << t.generator+1 << ']';
        }
        o << "],\"clips\":[";
        for(size_t i=0;i<s.automation.size();++i){
            const auto& a=s.automation[i];
            if(i)o << ',';
            o << '[' << a.id << ',' << a.first << ',' << a.end << ',' << a.lane+1 << ']';
        }
        o << "],\"scale\":[" << s.scaleRoot << ',' << s.scaleMode << ',' << int(s.scaleSnap) << ']';
        if(wide)o << ",\"minimumTicks\":" << s.minimumTicks;
        if(version>=19)o << ",\"loopEnabled\":" << int(s.loopEnabled());
        o << '}';
    }
    if(extensions){
        o << ",\"extensions\":{";
        bool first=true;
        auto section=[&](std::string_view name,auto write){
            if(!first)o << ',';
            first=false;
            o << '"' << name << "\":";
            write();
        };
        // The section order is part of the interchange contract. Never
        // sort only by ID: a pasted voice may precede an older source note.
        if(noteGroups)section("noteGroups",[&]{
            o << "{\"version\":1,\"notes\":[";
            bool comma=false;
            for(const auto& track:s.tracks)for(const auto& clip:track.clips)
                for(const auto& n:clip.notes)if(n.colorGroup || n.slideNote){
                    if(comma)o << ',';
                    comma=true;
                    o << '[' << n.id << ',' << n.colorGroup << ',' << int(n.slideNote) << ']';
                }
            o << "]}";
        });
        if(automationBindings)section("automationBindings",[&]{writeControlBindings(o,s);});
        if(!s.info.empty())section("projectInfo",[&]{writeProjectInfo(o,s.info);});
        if(nativeMedia)section("nativeMedia",[&]{
            o << "{\"version\":1,\"banks\":[";
            bool comma=false;
            for(int t=0;t<MaxTracks;++t)
                if(const auto& b=s.tracks[t].ay.binding;b && !b->bankSha.empty()){
                    if(comma)o << ',';
                    comma=true;
                    o << '[' << t+1 << ",\"" << b->bankSha << "\"]";
                }
            o << "]}";
        });
        if(nativeFx)section("nativeFx",[&]{
            o << "{\"version\":1,\"effects\":[";
            bool comma=false;
            for(int t=0;t<devices::BusCount;++t){
                const auto& bus=s.rack.bus[t];
                for(int j=0;j<bus.count;++j)
                    if(const auto* fx=std::get_if<devices::Neptunia>(&bus.entries[j].settings);fx && !fx->binarySha.empty()){
                        if(comma)o << ',';
                        comma=true;
                        o << '[' << t << ',' << bus.entries[j].id << ",\"" << fx->binarySha << "\"]";
                    }
            }
            o << "]}";
        });
        if(media.needed)section("audioClips",[&]{media.write(o,s);});
        if(audioLanes)section("audioLanes",[&]{writeAudioLanes(o,s);});
        if(s.storage.folder)section("projectStorage",[&]{writeStorage(o,s.storage);});
        if(assets::needed(s))section("projectAssets",[&]{assets::write(o,s,extendedWire);});
        o << '}';
    }
    o << "}\n";
    return std::move(o).str();
}
static Song parseSong(std::string_view in, int* schema, const fs::path* path) {
    codec::SourceBudget sources(size_t(MaxTracks)*MaxPcmSamples);
    const auto bytes=in.size();
    check(bytes <= MaxProject);
    auto space = [&] { in.remove_prefix(std::min(in.size(), in.find_first_not_of(" \n\t\r"))); };
    auto token = [&](std::string_view t) {
        space(); check(in.starts_with(t)); in.remove_prefix(t.size());
    };
    auto number = [&] {
        space();
        int n = 0;
        check(!in.empty() && in.front() >= '0' && in.front() <= '9');
        auto [p, ec] = std::from_chars(in.data(), in.data()+in.size(), n);
        check(ec == std::errc{} && (in.front() != '0' || p == in.data()+1));
        in.remove_prefix(p-in.data()); return n;
    };
    auto signedNumber = [&] {
        space();
        if (!in.starts_with("-")) return number();
        in.remove_prefix(1);
        check(!in.empty() && in.front() >= '1' && in.front() <= '9');
        return -number();
    };
    auto target = [&]() -> std::optional<int> {
        space();
        if (!in.starts_with("null")) return signedNumber();
        token("null");
        return {};
    };
    Song s;
    token("{\"schema\":"); int version=number(); check(version>=1 && version<=19);
    check(version>=8 || bytes<=LegacyMax);
    check(version>=10 || bytes<=HybridMax);
    const int count=wireTracks(version);
    auto tracks=std::span(s.tracks).first(count);
    const bool studio=version==3 || version==5 || version>=7;
    const bool rack=version==4 || version==5 || version==6 || version>=7;
    check(studio || in.size()<=(rack?512:256)*1024);
    token(",\"ppq\":960,\"meter\":[");
    auto& first=s.meter.points.front();first.numerator=number();token(",");first.denominator=number();
    check(studio || first==Signature{});
    token("],\"bpm\":");s.bpm=number();
    token(",\"nextId\":"); s.nextId = number(); token(",\"tracks\":[");
    int id = 0;
    for (auto& t : tracks) {
        if (id) token(",");
        token("{\"id\":"); check(number() == ++id);
        token(",\"gain\":"); t.gain = number();
        token(",\"mute\":"); int mute = number(); check(mute < 2); t.mute = mute;
        token(",\"clips\":[");
        int start = 0;
        for (auto& c : t.clips) {
            if (start) token(",");
            token("{\"id\":"); c.id = number();
            token(",\"start\":"); check(number() == start); start += ClipTicks;
            token(",\"notes\":["); space();
            while (!in.starts_with("]")) {
                if (!c.notes.empty()) token(",");
                check(c.notes.size() < (version>=14 ? MaxNotes : LegacyMaxNotes));
                token("["); int nid = number(); token(","); int tick = number();
                token(","); int length = number(); token(","); int pitch = number();
                token(","); int velocity = number(); space();
                if(version<14)check(pitch>=24 && pitch<=95 && tick<ClipTicks && length<=ClipTicks-tick);
                Note n{nid,tick,length,pitch,velocity};
                if (rack && in.starts_with(",")) {
                    token(","); n.fine = signedNumber();
                    token(","); n.pan = signedNumber();
                }
                token("]"); c.notes.push_back(n); space();
            }
            token("]}");
        }
        token("]}");
    }
    if (version>=2) {
        token("],\"automation\":["); space();
        while (!in.starts_with("]")) {
            if (!s.automation.empty()) token(",");
            check(s.automation.size()<(version>=10?MaxPlaylistClips:version>=8?MaxAutomation:version>=7?LegacyAutomation:7));
            token("["); int id=number(); token(","); int param=number(); token(","); int owner=number();
            check(owner<=count);
            check(version>=7||!isKinu(Param(param)));
            check(version>=8||!isMacro(Param(param)));
            Automation a{id,{Param(param),owner},{}};
            if(bound(a.target))check(version>=17 && owner==0);
            token(",["); space();
            while (!in.starts_with("]")) {
                if (!a.keys.empty()) token(",");
                check(a.keys.size()<256);
                token("["); int tick=number(); token(","); int value=number(); token(",");
                int hold=number(); check(hold<=1);
                int tension=0;
                if(version>=18){token(",");tension=signedNumber();}
                token("]"); space();
                a.keys.push_back({tick,value,hold!=0,tension});
            }
            token("]]"); space();
            s.automation.push_back(std::move(a));
        }
    }
    if(studio){
        token("],\"samples\":[");space();
        int previous=0;
        while(!in.starts_with("]")){
            if(previous)token(",");
            token("[");int owner=number();check(owner>previous&&owner<=count);previous=owner;
            token(",");int root=number();
            token(",");int rate=number();
            token(",");int channels=number();
            token(",\"");auto end=in.find('"');check(end!=std::string_view::npos);
            s.tracks[owner-1].sample={codec::readSource(rate,channels,in.substr(0,end)),root};
            in.remove_prefix(end);token("\"]");space();
        }
        token("],\"signatures\":[");space();
        while(!in.starts_with("]")){
            if(s.meter.points.size()>1)token(",");
            check(s.meter.points.size()<(version>=11?MaxSignatures:SongTicks/Step));
            token("[");int t=number();token(",");int n=number();token(",");int d=number();token("]");space();
            check(version>=11 || t<SongTicks);
            s.meter.points.push_back({t,n,d});
        }
        token("],\"balance\":[");
        for(auto& track:tracks){track.balance=number();token(",");}
        s.master=number();space();
        if(in.starts_with("],\"placements\":[")){
            token("],\"placements\":[");space();
            int previous=-1;
            while(!in.starts_with("]")){
                if(previous>=0)token(",");
                token("[");int owner=number();token(",");int slot=number();token(",");
                int source=number();token(",");int length=number();
                check(version>=14 || source<=ClipTicks);
                check(owner>=1 && owner<=count && slot<=1);
                int onset=-1;
                if(version>=11){token(",");onset=number()-1;}
                else check(length<=SongTicks-slot*ClipTicks);
                token("]");space();
                int index=(owner-1)*2+slot;check(index>previous);previous=index;
                s.tracks[owner-1].placements[slot]={source,length,onset};
            }
        }
    }
    token("]");
    if (rack) {
        int rackSchema=version==5?6:version;
        if(version>=9){
            token(",\"rackSchema\":");rackSchema=number();
            if(version==16)check(rackSchema==16);
            else if(version>=14)check((version>=17 && rackSchema==16) || rackSchema==6 || rackSchema==8 || rackSchema==12 || rackSchema==13);
            else check(version>=12 ? rackSchema==version : rackSchema==6 || rackSchema==8);
        }
        token(",\"rack\":");
        s.rack = devices::decodeRack(in,path,rackSchema,count);
        space();
        if (in.starts_with(",\"slides\":[")) {
            token(",\"slides\":["); space();
            std::map<int,Note*> notes;
            for (auto& t : s.tracks) for (auto& c : t.clips)
                for (auto& n : c.notes) notes.emplace(n.id,&n);
            bool more = false;
            while (!in.starts_with("]")) {
                if (more) token(",");
                token("["); auto it = notes.find(number()); token(",");
                check(it != notes.end() && it->second->slides.size() < size_t(MaxSlides));
                int offset = number(); token(","); int length = number(); token(",");
                auto key = target();
                if(version<14)check(!key || (*key>=24 && *key<=95));
                Slide g{offset,length,key.value_or(-1)};
                space();
                if (in.starts_with(",")) {
                    token(","); g.fine = target();
                    token(","); g.pan = target();
                    token(","); g.volume = target();
                }
                token("]"); space();
                it->second->slides.push_back(g);
                more = true;
            }
            token("]");
        }
    }
    if(version>=9) {
        auto hexField=[&](std::size_t max) {
            token("\""); auto end=in.find('"');
            check(end!=std::string_view::npos && end<=max);
            const auto value=in.substr(0,end); in.remove_prefix(end+1);
            check(VstBinding::hex(value,end));
            return value;
        };
        bool any=false;
        for(int fx=0;fx<2;++fx) {
            if(fx && !in.starts_with(",\"vst3fx\":["))break;
            token(fx?",\"vst3fx\":[":",\"vst3\":["); space();
            int previous=0;
            while(!in.starts_with("]")) {
                if(previous)token(",");
                token("["); const int track=number();
                check(track>previous && track<=count);previous=track;any=true;
                token(","); const auto id=hexField(32);
                token(","); const auto digest=hexField(64);
                token(","); const auto bytes=hexField(VstBinding::MaxState*2);
                check(!bytes.empty() && bytes.size()%2==0);
                auto binding=std::make_shared<VstBinding>();
                binding->classId=id; binding->binarySha=digest; binding->state.reserve(bytes.size()/2);
                auto nibble=[](char c){return c<='9'?c-'0':c-'a'+10;};
                for(size_t i=0;i<bytes.size();i+=2)
                    binding->state.push_back(uint8_t(16*nibble(bytes[i])+nibble(bytes[i+1])));
                check(binding->valid());
                auto& t=s.tracks[track-1];
                if(fx){
                    token(",");t.externalFx.mix=number();token(",");const int bypass=number();check(bypass<=1);
                    t.externalFx.bypass=bypass!=0;t.externalFx.source.binding=std::move(binding);
                }else t.external.binding=std::move(binding);
                token("]");space();
            }
            token("]");space();
        }
        check(any || version>=10);
        if(version>=15){
            token(",\"ayplug\":[");space();
            int previous=0;
            while(!in.starts_with("]")){
                if(previous)token(",");
                token("[");const int lane=number();check(lane>previous && lane<=count);previous=lane;
                auto b=std::make_shared<AyBinding>();
                token(",\"");const auto end=in.find('"');check(end!=in.npos && end<=127);
                b->id=in.substr(0,end);in.remove_prefix(end+1);
                token(",");b->binarySha=hexField(64);
                token(",");const int glide=number();check(glide<=1);b->glide=glide!=0;
                token(",");b->firstKey=number()-1;token(",");b->lastKey=number()-1;
                token(",");const auto bytes=hexField(2*AyBinding::MaxState);
                check(bytes.size()%2==0);b->state.reserve(bytes.size()/2);
                auto nibble=[](char c){return c<='9'?c-'0':c-'a'+10;};
                for(size_t i=0;i<bytes.size();i+=2)
                    b->state.push_back(uint8_t(16*nibble(bytes[i])+nibble(bytes[i+1])));
                check(b->valid());s.tracks[lane-1].ay.binding=std::move(b);
                token("]");space();
            }
            check(previous>0 || version>=16);token("]");space();
        }
        if(version>=10){
            token(",\"playlist\":{\"cycle\":[");s.cycle.first=number();token(",");s.cycle.end=number();
            if(version==10){
                check(s.cycle.valid() && s.cycle.end<=SongTicks);
                if(s.cycle==Cycle{0,SongTicks})s.cycle={};
            }
            token("],\"channels\":[");
            for(size_t i=0;i<tracks.size();++i){
                auto& t=s.tracks[i];
                if(i)token(",");
                token("[");int active=number();check(active<=1);t.active=bool(active);
                token(",");auto name=hexField(384);check(name.size()%2==0);
                auto nibble=[](char c){return c<='9'?c-'0':c-'a'+10;};
                for(size_t j=0;j<name.size();j+=2)t.name.push_back(char(nibble(name[j])*16+nibble(name[j+1])));
                token(",");t.generator=number()-1;token("]");
            }
            token("],\"clips\":[");
            for(size_t i=0;i<s.automation.size();++i){
                auto& a=s.automation[i];
                if(i)token(",");
                token("[");check(number()==a.id);
                token(",");a.first=number();token(",");a.end=number();token(",");a.lane=number()-1;token("]");
                check(version>=11 || a.end<=SongTicks);
            }
            token("],\"scale\":[");s.scaleRoot=number();token(",");s.scaleMode=number();
            token(",");int snap=number();check(snap<=1);s.scaleSnap=bool(snap);token("]");
            if(version>=11){token(",\"minimumTicks\":");s.minimumTicks=number();}
            if(version>=19){token(",\"loopEnabled\":");const int on=number();check(on<=1);s.setLoopEnabled(on!=0);}
            token("}");
        }
    }
    if(version>=17){
        token(",\"extensions\":{");
        bool seen=false;
        auto section=[&](std::string_view prefix,auto read){
            // Probe without consuming a separator or the next optional
            // field. The closing brace rejects duplicates and unknown keys.
            space();
            auto saved=in;
            if(seen){
                if(!in.starts_with(','))return;
                in.remove_prefix(1);space();
            }
            if(!in.starts_with(prefix)){in=saved;return;}
            in.remove_prefix(prefix.size());
            read();seen=true;
        };
        section("\"noteGroups\":",[&]{
            token("{\"version\":");check(number()==1);
            token(",\"notes\":[");
            token("[");int id=number();
            // The score is already bounded. Resolve each sparse row with
            // one forward cursor, never an allocation indexed by file IDs.
            bool done=false;
            for(auto& track:s.tracks)for(auto& clip:track.clips){
                if(done)break;
                for(auto& n:clip.notes){
                    if(n.id!=id)continue;
                    token(",");const int group=number();
                    token(",");const int targetNote=number();token("]");
                    check(group<NoteGroups && targetNote<2 && (group || targetNote));
                    n.colorGroup=group;n.slideNote=bool(targetNote);
                    space();
                    if(in.starts_with(']')){done=true;break;}
                    token(",");token("[");id=number();
                }
            }
            check(done);token("]");token("}");
        });
        // The playlist already carries the ids, timing and curves. Require a
        // complete matching descriptor table exactly when there are bindings.
        bool bindingsRead=false;
        section("\"automationBindings\":",[&]{
            space();readControlBindings(in,s);bindingsRead=true;
        });
        check(bindingsRead==hasControlBindings(s));
        section("\"projectInfo\":",[&]{space();s.info=readProjectInfo(in);});
        section("\"nativeMedia\":",[&]{
            token("{\"version\":");check(number()==1);token(",\"banks\":[");
            int last=0;
            do{
                if(last)token(",");
                token("[");const int lane=number();
                check(lane>last && lane<=MaxTracks && s.tracks[lane-1].active);
                last=lane;token(",\"");
                check(in.size()>=65 && in[64]=='"');
                const auto digest=in.substr(0,64);
                in.remove_prefix(65);
                auto& source=s.tracks[lane-1].ay.binding;
                check(source && VstBinding::hex(digest,64));
                auto b=std::make_shared<AyBinding>(*source);
                b->bankSha=digest;source=std::move(b);
                token("]");space();
            }while(in.starts_with(','));
            token("]");token("}");
        });
        section("\"nativeFx\":",[&]{
            token("{\"version\":");check(number()==1);token(",\"effects\":[");
            for(;;){
                token("[");const int bus=number();token(",");const int id=number();
                check(bus>=0 && bus<devices::BusCount);
                auto* item=s.rack.bus[bus].find(id);check(item);
                auto* effect=std::get_if<devices::Neptunia>(&item->settings);
                check(effect && effect->binarySha.empty());token(",\"");
                check(in.size()>=65 && in[64]=='\"');
                const auto digest=in.substr(0,64);check(VstBinding::hex(digest,64));
                effect->binarySha=digest;
                in.remove_prefix(65);
                token("]");space();
                if(!in.starts_with(','))break;
                token(",");
            }
            token("]");token("}");
        });
        section("\"audioClips\":",[&]{
            readAudioClips(s,token,number,signedNumber,[&](char c){space();return in.starts_with(c);});
        });
        section("\"audioLanes\":",[&]{
            readAudioLanes(s,in,token,number,signedNumber,[&](char c){space();return in.starts_with(c);});
        });
        section("\"projectStorage\":",[&]{space();s.storage=readStorage(in);});
        section("\"projectAssets\":",[&]{
            assets::read(s,in,token,number,signedNumber,target,[&](char c){space();return in.starts_with(c);},version>=18);
        });
        check(seen || version>=18);token("}");
    }
    token("}"); space(); check(in.empty() && s.valid());
    if(!s.storage.folder){
        storage::recordings(s,[](const auto& data){check(!data->source.missing);});
        for(const auto& i:s.rack.instruments)check(!i.font || !i.font->missing());
    }else if(path){storage::resolve(s,*path);check(s.valid());}
    if(version==14)check(widePiano(s));
    check((version==19)==s.overrideLoopDefault);
    check((version>=18)==(s.overrideLoopDefault || requiresV18(s)));
    if (schema) *schema=version;
    return s;
}
Song decode(std::string_view in,int* schema) {
    return parseSong(in,schema,nullptr);
}
Song readSong(const fs::path& path,int* schema) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    auto len = f.tellg();
    check(len >= 0 && len <= std::streamoff(MaxProject));
    std::string in(size_t(len), '\0'); f.seekg(0);
    check(bool(f.read(in.data(), len))); return parseSong(in,schema,&path);
}
// Stage in an exclusively created sibling directory. Never truncate the target.
void io::writeAtomic(const fs::path& path, const std::function<void(std::ostream&)>& write) {
    fs::path stage = path; stage += ".saving";
    if (!fs::create_directory(stage)) throw std::runtime_error("Staging directory exists");
    fs::path tmp = stage / "part";
    try {
        std::ofstream out;
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out.open(tmp, std::ios::binary);
        write(out); out.close();
#ifdef _WIN32
        if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace the destination");
#else
        fs::rename(tmp, path);
#endif
    } catch (...) {
        std::error_code ec;
        fs::remove(tmp, ec); fs::remove(stage, ec); throw;
    }
    std::error_code ec; fs::remove(stage, ec);
}
void saveWorkerSnapshot(const Song& song,const fs::path& path){
    if(!song.storage.folder){saveSong(song,path);return;}
    auto transient=std::make_unique<Song>(song);
    transient->storage={};
    for(const auto& i:transient->rack.instruments)if(i.font && i.font->missing()){
        // Preserve the unavailable silent instrument instead of activating
        // a legacy synth. Use an isolated, self-contained worker snapshot.
        transient->storage={true,false,true,std::string(32,'0')};
        std::map<const Sample*,SamplePtr> copied;
        storage::recordings(*transient,[&](SamplePtr& take){
            auto& plain=copied[take.get()];
            if(!plain){auto pcm=std::make_shared<Sample>(*take);pcm->source={};plain=std::move(pcm);}
            take=plain;
        });
        break;
    }
    saveSong(*transient,path);
}
void saveSong(const Song& song,const fs::path& path){saveFolderSong(song,path,{});}
void saveFolderSong(const Song& song,const fs::path& path,const fs::path& previous) {
    if (fs::exists(path)) (void)readSong(path); // Protect newer/unknown schemas.
    auto data = encode(song);
    check(data.size()<=MaxProject);
    if(song.storage.folder)storage::collect(song,path,previous);
    else devices::saveBanks(song.rack,path);
    io::writeAtomic(path, [&](auto& o) { o << data; });
}
}
