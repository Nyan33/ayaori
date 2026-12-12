// SPDX-License-Identifier: GPL-3.0-only
#include "project.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace ayaori;
namespace fs = std::filesystem;
static void require(bool ok) { if (!ok) throw std::runtime_error("Check failed"); }
template<class F> void reject(F f) {
    try { f(); } catch (...) { return; }
    throw std::runtime_error("Expected failure");
}
int main() {
    Song s;
    for (int tick : {0, Step, 4*Step})
        s.tracks[1].clips[0].notes.push_back({s.nextId++,tick,Step,44,106});
    s.bpm = 137;
    for (int rate : {44100,48000}) {
        auto p = compile(s, rate);
        require(p.events.size() == 6 && !p.events[1].on && p.events[2].on);
        require(p.events[1].frame == p.events[2].frame && p.events[2].frame == int(std::lround(15.*rate/137)));
        std::vector<float> ref(p.frames*2);
        render(p, 0, p.frames, ref.data());
        require(std::all_of(ref.begin(),ref.end(),[](float f){ return std::isfinite(f); }));
        require(*std::max_element(ref.begin(),ref.end()) > .1f);
        require(std::all_of(ref.begin()+2*p.events[3].frame, ref.begin()+2*p.events[4].frame,
                            [](float v){return v == 0;}));
        for (int block : {64,128,256,0}) {
            std::vector<float> audio(p.frames*2);
            int i = 0, events = 0;
            while (i < p.frames) {
                int n = std::min(p.frames-i, block ? block : (i*37)%513+1);
                for (auto& e : p.events) if (e.frame >= i && e.frame < i+n) ++events;
                render(p,i,n,audio.data()+i*2);
                i += n;
            }
            require(i == p.frames && events == 6 && ref == audio);
        }
        float edge[400];
        render(p,p.frames-100,200,edge,true);
        require(std::equal(edge+200,edge+400,ref.begin()));
        render(p,p.frames,200,edge); require(std::all_of(edge,edge+400,[](float x){return x==0;}));
        render(p,100,200,edge); require(std::equal(edge,edge+400,ref.begin()+200));
    }
    auto d = demo();
    History session; session.song = d;
    auto& song = session.song;
    song.duplicate(1,0); song.tracks[1].clips[1].notes.back().pitch++;
    require(song.tracks[1].clips[0] == d.tracks[1].clips[0]);
    require(session.commit(d)); auto after = song;
    require(session.undo() && song == d && session.redo() && song == after);
    require(decode(encode(song)) == song);
    reject([&]{ decode(encode(song)+"garbage"); });
    reject([&]{ decode(encode(song).substr(0,200)); });
    auto bad = song; bad.tracks[0].clips[0].notes[0].length = -1;
    require(!bad.valid());
    auto dir = fs::temp_directory_path() / "ayaori-prototype-test";
    require(fs::create_directory(dir));
    auto project = dir/"test.ayaori", wav = dir/"test.wav";
    saveSong(song,project);
    fs::create_directory(dir/"test.ayaori.saving");
    reject([&] { saveSong(d,project); });
    require(readSong(project) == song);
    fs::remove(dir/"test.ayaori.saving");
    saveSong(d,project); require(readSong(project) == d);
    std::ofstream(project) << "{\"schema\":2}";
    reject([&]{ saveSong(song,project); }); require(fs::file_size(project)==12);
    auto p = compile(d);
    require(p.frames == 768000);
    writeWav(p,wav); require(fs::file_size(wav)==44+4*768000);
    fs::remove(wav); fs::remove(project); fs::remove(dir);
    std::cout << "Scheduling, rendering, edits, project safety and WAV passed\n";
}
