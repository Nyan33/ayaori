// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../player.hpp"
#include "../studies.hpp"
#include "check.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;
namespace fs = std::filesystem;
int main(int argc, char** argv) {
    auto song = studies();
    const auto dir = fs::temp_directory_path() / ("ayaori-device-wav-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(dir));
    auto path = dir / "performance.ayaori";
    saveSong(song,path);
    for (int rate : {44100,48000}) {
        Stream session(readSong(path),rate);
        const auto wave = dir / "performance.wav";
        writeWav(session.plan,wave);
        std::ifstream in(wave,std::ios::binary);
        in.seekg(44);
        std::array<float,1024> audio{};
        std::array<uint8_t,2048> bytes{};
        int peak = 0;
        for (int pos = 0; pos < session.plan.frames;) {
            const int n = std::min(512,session.plan.frames-pos);
            session.render(pos,n,audio.data());
            CHECK(in.read(reinterpret_cast<char*>(bytes.data()),n*4));
            for (int i = 0; i < n*2; ++i) {
                const auto pcm = int16_t(bytes[2*i] | (uint16_t(bytes[2*i+1]) << 8));
                CHECK(quantize(audio[i]) == pcm);
                peak = std::max(peak,std::abs(int(pcm)));
            }
            pos += n;
        }
        CHECK(peak > 1000 && peak < 32767 && in.peek() == EOF);
        in.close();
        if (argc > 1 && rate == Rate) fs::copy_file(wave,fs::path(argv[1])/"Ayaori-Thread-Studies.wav");
        fs::remove(wave);
        std::cout << rate << " Hz: " << 2*session.plan.frames << " samples identical from playback and WAV, "
                  << peak << " peak\n";
    }
    if (argc > 1) fs::copy_file(path,fs::path(argv[1])/"Ayaori-Thread-Studies.ayaori");
    fs::remove(path); fs::remove(dir);
    Cue cue(song,2,69,105);
    Cue dry(demo(),2,69,105);
    CHECK(cue.audio != dry.audio);
    std::vector<float> out(cue.audio.size()+16);
    for (int pos=0; pos<int(cue.audio.size()/2); pos+=512)
        cue.add(pos,512,out.data()+pos*2);
    CHECK(std::equal(cue.audio.begin(),cue.audio.end(),out.begin()));
    CHECK(std::any_of(out.begin(),out.end(),[](float v){return v > .01f;}));
    CHECK(out[out.size()-17] == 0);
}
