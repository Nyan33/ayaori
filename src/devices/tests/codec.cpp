// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../digest.hpp"
#include "../factory_bank.hpp"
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
static std::string read(const fs::path& path) {
    std::ifstream f(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(f),{}};
}

int main(int argc, char** argv) {
    CHECK(sha256({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256(std::vector<uint8_t>{'a','b','c'}) ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256(std::vector<uint8_t>(1000000,'a')) ==
          "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    auto s = studies();
    CHECK(s.create(Tempo));
    int schema = 0;
    auto data = encode(s);
    auto copy = decode(data, &schema);
    CHECK(copy == s && schema == 4 && encode(copy) == data);
    auto p = compile(s), q = compile(copy);
    std::vector<float> a(2*Rate), b(2*Rate);
    Player(p).render(p,0,Rate,a.data());
    Player(q).render(q,0,Rate,b.data());
    CHECK(a == b);

    const auto dir = fs::temp_directory_path() / ("ayaori-device-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    CHECK(fs::create_directory(dir));
    auto path = dir / "session.ayaori";
    saveSong(s,path);
    CHECK(readSong(path) == s);
    CHECK(std::distance(fs::directory_iterator(dir),fs::directory_iterator()) == 1);

    // Another valid, self-generated bank stands in for a user's external file.
    auto bytes = factoryBank();
    const std::string label = "Thread Studies";
    auto where = std::search(bytes.begin(),bytes.end(),label.begin(),label.end());
    CHECK(where != bytes.end());
    *where = 'B';
    auto bank = argc > 1 ? SoundFont::load(argv[1]) : SoundFont::parse(bytes);
    auto& patch = bank->presets().front();
    auto& inst = s.rack.instruments[2];
    inst = {true,bank,patch.bank,patch.program};
    s.rack.instruments[0] = inst;
    saveSong(s, path);
    auto file = dir / ("ayaori-" + bank->digest() + ".sf2");
    CHECK(fs::exists(file) && fs::file_size(file) == bank->bytes().size());
    auto restored = readSong(path);
    CHECK(restored == s);
    CHECK(restored.rack.instruments[0].font == restored.rack.instruments[2].font);
    CHECK(std::distance(fs::directory_iterator(dir),fs::directory_iterator()) == 2);
    auto original = read(path);
    CHECK(original.find(bank->digest()) != std::string::npos);
    CHECK(original.find(dir.string()) == std::string::npos);
    reject([&]{ decode(original); }); // No implicit current-directory access.
    fs::rename(file, dir/"moved.sf2");
    reject([&]{ readSong(path); });
#ifndef _WIN32
    fs::create_symlink(dir/"moved.sf2",file);
    reject([&]{ readSong(path); });
    fs::remove(file);
#endif
    std::ofstream(file,std::ios::binary) << "not a bank";
    reject([&]{ readSong(path); });
    reject([&]{ saveSong(s,path); });
    CHECK(read(path) == original && read(file) == "not a bank");
    fs::remove(file);
    fs::rename(dir/"moved.sf2",file);
    auto wrong = original;
    wrong.replace(wrong.find(bank->digest()),64,"../bank.sf2");
    std::ofstream(path,std::ios::binary) << wrong;
    reject([&]{ readSong(path); });
    fs::remove(file);
    fs::remove(path);
    fs::remove(dir);
    std::cout << "Rack and audio roundtrip, shared SF2, SHA-256, missing/damaged bank refused: "
              << bank->name() << '\n';
}
