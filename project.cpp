// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "atomic_file.hpp"
#include "sample_codec.hpp"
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
// v3 only embeds validated canonical PCM. A project never authorizes external file reads.
static constexpr size_t MaxProject = 24 * 1024 * 1024;
std::string encode(const Song& s) {
    check(s.valid());
    std::ostringstream o;
    o.imbue(std::locale::classic());
    bool extended=s.master!=100 || s.meter!=Meter{} || std::any_of(s.tracks.begin(),s.tracks.end(),[](auto& t){return t.balance!=50 || bool(t.sample.data) || t.placements!=std::array<Placement,2>{};});
    auto first=s.meter.points.front();
    o << "{\"schema\":" << (extended?3:2) << ",\"ppq\":960,\"meter\":[" << first.numerator
      << ',' << first.denominator << "],\"bpm\":" << s.bpm
      << ",\"nextId\":" << s.nextId << ",\"tracks\":[";
    int id = 0;
    for (auto& t : s.tracks) {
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
                o << '[' << n.id << ',' << n.tick << ',' << n.length << ',' << n.pitch << ',' << n.velocity << ']';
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
            o << '[' << k.tick << ',' << k.value << ',' << int(k.hold) << ']';
        }
        o << "]]";
    }
    if(extended){
        o << "],\"samples\":[";
        bool comma=false;
        for(int i=0;i<3;i++){
            const auto& slot=s.tracks[i].sample;
            if(!slot.data)continue;
            if(comma)o << ',';
            comma=true;
            o << '[' << i+1 << ',' << slot.rootKey << ',' << slot.data->rate << ',' << slot.data->channels << ",\"";
            codec::writePcm(o,*slot.data);
            o << "\"]";
        }
        o << "],\"signatures\":[";
        for(size_t i=1;i<s.meter.points.size();++i){
            if(i!=1)o << ',';
            const auto& m=s.meter.points[i];
            o << '[' << m.tick << ',' << m.numerator << ',' << m.denominator << ']';
        }
        o << "],\"balance\":[";
        for(auto& track:s.tracks)o << track.balance << ',';
        o << s.master;
        bool first=true;
        for(int t=0;t<3;++t)for(int slot=0;slot<2;++slot){
            auto p=s.tracks[t].placements[slot];
            if(p==Placement{})continue;
            o << (first?"],\"placements\":[":",");first=false;
            o << '[' << t+1 << ',' << slot << ',' << p.source << ',' << p.length << ']';
        }
    }
    return o.str() + "]}\n";
}
Song decode(std::string_view in,int* schema) {
    check(in.size() <= MaxProject);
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
    Song s;
    token("{\"schema\":"); int version=number(); check(version>=1 && version<=3);
    check(version==3 || in.size()<=256*1024);
    token(",\"ppq\":960,\"meter\":[");
    auto& first=s.meter.points.front();first.numerator=number();token(",");first.denominator=number();
    check(version==3 || first==Signature{});
    token("],\"bpm\":");s.bpm=number();
    token(",\"nextId\":"); s.nextId = number(); token(",\"tracks\":[");
    int id = 0;
    for (auto& t : s.tracks) {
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
                check(c.notes.size() < MaxNotes);
                token("["); int nid = number(); token(","); int tick = number();
                token(","); int length = number(); token(","); int pitch = number();
                token(","); int velocity = number(); token("]");
                c.notes.push_back({nid, tick, length, pitch, velocity}); space();
            }
            token("]}");
        }
        token("]}");
    }
    if (version>=2) {
        token("],\"automation\":["); space();
        while (!in.starts_with("]")) {
            if (!s.automation.empty()) token(",");
            check(s.automation.size()<7);
            token("["); int id=number(); token(","); int param=number(); token(","); int owner=number();
            Automation a{id,{Param(param),owner},{}};
            token(",["); space();
            while (!in.starts_with("]")) {
                if (!a.keys.empty()) token(",");
                check(a.keys.size()<256);
                token("["); int tick=number(); token(","); int value=number(); token(",");
                int hold=number(); check(hold<=1); token("]"); space();
                a.keys.push_back({tick,value,hold!=0});
            }
            token("]]"); space();
            s.automation.push_back(std::move(a));
        }
    }
    if(version>=3){
        token("],\"samples\":[");space();
        int previous=0;
        while(!in.starts_with("]")){
            if(previous)token(",");
            token("[");int owner=number();check(owner>previous&&owner<=3);previous=owner;
            token(",");int root=number();
            token(",");int rate=number();
            token(",");int channels=number();
            token(",\"");auto end=in.find('"');check(end!=std::string_view::npos);
            s.tracks[owner-1].sample={codec::readPcm(rate,channels,in.substr(0,end)),root};
            in.remove_prefix(end);token("\"]");space();
        }
        token("],\"signatures\":[");space();
        while(!in.starts_with("]")){
            if(s.meter.points.size()>1)token(",");
            check(s.meter.points.size()<SongTicks/Step);
            token("[");int t=number();token(",");int n=number();token(",");int d=number();token("]");space();
            s.meter.points.push_back({t,n,d});
        }
        token("],\"balance\":[");
        for(auto& track:s.tracks){track.balance=number();token(",");}
        s.master=number();space();
        if(in.starts_with("],\"placements\":[")){
            token("],\"placements\":[");space();
            int previous=-1;
            while(!in.starts_with("]")){
                if(previous>=0)token(",");
                token("[");int owner=number();token(",");int slot=number();token(",");
                int source=number();token(",");int length=number();token("]");space();
                check(owner>=1 && owner<=3 && slot<=1);
                int index=(owner-1)*2+slot;check(index>previous);previous=index;
                s.tracks[owner-1].placements[slot]={source,length};
            }
        }
    }
    token("]}"); space(); check(in.empty() && s.valid());
    if (schema) *schema=version;
    return s;
}
Song readSong(const fs::path& path,int* schema) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    auto len = f.tellg();
    check(len >= 0 && len <= std::streamoff(MaxProject));
    std::string in(size_t(len), '\0'); f.seekg(0);
    check(bool(f.read(in.data(), len))); return decode(in,schema);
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
void saveSong(const Song& song, const fs::path& path) {
    if (fs::exists(path)) (void)readSong(path); // Protect newer/unknown schemas.
    auto data = encode(song);
    io::writeAtomic(path, [&](auto& o) { o << data; });
}
void writeWav(const Plan& plan, const fs::path& path) {
    io::writeAtomic(path, [&](auto& o) {
        auto put = [&](uint32_t x, int n) { while (n--) { o.put(char(x & 255)); x >>= 8; } };
        o << "RIFF"; put(36 + plan.frames*4,4); o << "WAVEfmt "; put(16,4);
        put(1,2); put(2,2); put(plan.rate,4); put(plan.rate*4,4); put(4,2); put(16,2);
        o << "data"; put(plan.frames*4,4);
        std::array<float, 4096> buf;
        for (int p = 0; p < plan.frames; p += 2048) {
            int n = std::min(2048, plan.frames-p);
            render(plan, p, n, buf.data());
            for (int i = 0; i < n*2; ++i) put(uint16_t(quantize(buf[i])),2);
        }
    });
}
}
