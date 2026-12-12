// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../player.hpp"
#include "check.hpp"
#include <iostream>
#include <fstream>
#include <array>

using namespace ayaori;
namespace fs = std::filesystem;
static std::string canonicalFixture(const fs::path& path) {
    // Git on Windows can materialize CRLF even when the committed bytes
    // use LF. Normalize only line endings, never keys, spaces or numbers.
    std::ifstream in(path,std::ios::binary);
    CHECK(in);
    std::string bytes{std::istreambuf_iterator<char>(in), {}};
    for(size_t p=0; (p=bytes.find("\r\n",p))!=bytes.npos; ++p)bytes.erase(p,1);
    return bytes;
}
int main(int argc,char** argv) try {
    int schema=0;
    for (const auto& [name,version] : std::array<std::pair<const char*,int>,4>{{
             {"studio-v3.ayaori",3},{"v4.ayaori",4},{"v4-slides.ayaori",4},{"rack-v6.ayaori",6}}}) {
        auto song=readSong(name,&schema);
        CHECK(schema==version && song.valid());
        auto serialized=encode(song);
        const auto restored=decode(serialized,&schema);
        CHECK(schema==(version==4?6:version) && restored==song && encode(restored)==serialized);
        auto fixture=canonicalFixture(name);
        if(version!=4)CHECK(serialized==fixture);
        std::string crlf;
        for(char b:fixture){if(b=='\n')crlf+='\r';crlf+=b;}
        CHECK(decode(crlf)==song);
        if(argc>1)writeWav(compile(restored),fs::path(argv[1])/(std::string(name)+".wav"));
        std::cout << name << " -> v" << schema << ": equivalent tracks and devices\n";
    }
    auto s=readSong("studio-v3.ayaori");
    s.rack=readSong("rack-v6.ayaori").rack;
    CHECK(s.rack.bus[1].count==10 && !s.rack.bus[1].find(7)->enabled() && s.rack.bus[1].find(8)->mix==30);
    auto& note=s.tracks[1].clips[0].notes.front();
    note.fine=33; note.pan=-18;
    note.slides.push_back({0,Step,62,-8,0,80});
    CHECK(s.valid());
    const auto combined=encode(s);
    auto restored=decode(combined,&schema);
    CHECK(schema==5 && s==restored && combined==encode(restored));
    for (char c : {'3','4','6','7'}) {
        auto bad=combined;
        bad.at(bad.find(":5,")+1)=c;
        reject([&]{decode(bad);});
    }
    saveSong(s,"combined-v5.ayaori");
    CHECK(readSong("combined-v5.ayaori",&schema)==s && schema==5);
    std::cout << "v5: embedded PCM, patterns, meter, levels, tempo, note expression, SF2 and ten inserts survived disk roundtrip\n";
    return 0;
} catch(const std::exception& e) {
    std::cerr << "Project compatibility: " << e.what() << '\n';
    return 1;
}
