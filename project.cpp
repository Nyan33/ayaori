// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include "src/devices/codec.hpp"
#include "src/devices/player.hpp"
#include <charconv>
#include <fstream>
#include <map>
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
static constexpr int ProjectLimit = 512*1024;
static void check(bool ok) {
    if (!ok) throw std::runtime_error("Invalid or unsupported Ayaori project");
}
// A deliberately narrow JSON profile: canonical key order; arrays of integers.
// Ordered insert chains use schema 6. Banks use fixed IDs, never paths.
std::string encode(const Song& s) {
    check(s.valid());
    std::ostringstream o;
    o.imbue(std::locale::classic());
    bool hasSlides = false, hasInitialMix = false;
    for (const auto& t : s.tracks)
        for (const auto& c : t.clips)
            for (const auto& n : c.notes) {
                hasSlides |= !n.slides.empty();
                hasInitialMix |= (n.fine || n.pan);
            }
    const bool devicesPresent = hasInitialMix || hasSlides || s.rack != devices::State{};
    o << "{\"schema\":" << (devicesPresent ? 6 : 2)
      << ",\"ppq\":960,\"meter\":[4,4],\"bpm\":" << s.bpm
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
            o << '[' << k.tick << ',' << k.value << ',' << int(k.hold) << ']';
        }
        o << "]]";
    }
    o << "]";
    if (devicesPresent) o << ",\"rack\":" << devices::encodeRack(s.rack);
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
    return o.str() + "}\n";
}
static Song parseSong(std::string_view in, int* schema, const fs::path* path) {
    check(in.size() <= ProjectLimit);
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
    token("{\"schema\":"); int version=number(); check(version==1 || version==2 || version==4 || version==6);
    token(",\"ppq\":960,\"meter\":[4,4],\"bpm\":"); s.bpm = number();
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
                token(","); int velocity = number(); space();
                Note n{nid,tick,length,pitch,velocity};
                if ((version == 4 || version == 6) && in.starts_with(",")) {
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
    token("]");
    if (version == 4 || version == 6) {
        token(",\"rack\":");
        s.rack = devices::decodeRack(in,path,version);
        space();
        if (in.starts_with(",")) {
            token(",\"slides\":["); space();
            std::map<int,Note*> notes;
            for (auto& t : s.tracks) for (auto& c : t.clips)
                for (auto& n : c.notes) notes.emplace(n.id,&n);
            bool more = false;
            while (!in.starts_with("]")) {
                if (more) token(",");
                token("["); auto it = notes.find(number()); token(",");
                check(it != notes.end() && it->second->slides.size() < size_t(ClipTicks / Step));
                int offset = number(); token(","); int length = number(); token(",");
                auto key = target();
                check(!key || *key >= 24);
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
    token("}"); space(); check(in.empty() && s.valid());
    if (schema) *schema=version;
    return s;
}
Song decode(std::string_view in,int* schema) {
    return parseSong(in,schema,nullptr);
}
Song readSong(const fs::path& path,int* schema) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    auto len = f.tellg();
    check(len >= 0 && len <= ProjectLimit);
    std::string in(size_t(len), '\0'); f.seekg(0);
    check(bool(f.read(in.data(), len))); return parseSong(in,schema,&path);
}
// Stage in an exclusively created sibling directory. Never truncate the target.
template<class Write> static void replace(const fs::path& path, Write write) {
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
    devices::saveBanks(song.rack,path);
    replace(path, [&](auto& o) { o << data; });
}
void writeWav(const Plan& plan, const fs::path& path) {
    replace(path, [&](auto& o) {
        auto put = [&](uint32_t x, int n) { while (n--) { o.put(char(x & 255)); x >>= 8; } };
        o << "RIFF"; put(36 + plan.frames*4,4); o << "WAVEfmt "; put(16,4);
        put(1,2); put(2,2); put(plan.rate,4); put(plan.rate*4,4); put(4,2); put(16,2);
        o << "data"; put(plan.frames*4,4);
        devices::Player stream(plan);
        std::array<float, 4096> buf;
        for (int p = 0; p < plan.frames; p += 2048) {
            int n = std::min(2048, plan.frames-p);
            stream.render(plan, p, n, buf.data());
            for (int i = 0; i < n*2; ++i) put(uint16_t(quantize(buf[i])),2);
        }
    });
}
}
