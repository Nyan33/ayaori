// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../factory_bank.hpp"
#include "../player.hpp"
#include "check.hpp"
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static std::vector<float> audio(const Song& s) {
    auto plan = compile(s);
    std::vector<float> x(Rate*2);
    Player(plan).render(plan,0,Rate,x.data());
    return x;
}

int main() {
    for (int original : {1,2}) {
        int schema;
        auto initial = readSong(original == 1 ? "v1.ayaori" : "device-v2.ayaori", &schema);
        CHECK(schema == original && initial.rack == State{});
        CHECK(decode(encode(initial),&schema) == initial && schema == 2);
        if (original == 2) CHECK(initial.automation.at(0).keys.back().value == 144);
        auto dry = audio(initial);
        History h;
        h.song = initial;
        auto& rack = h.song.rack;
        rack.instruments[0] = {true,SoundFont::parse(factoryBank()),1,7};
        rack.bus[0].append(Fx::Delay);
        CHECK(h.commit(initial));
        auto loaded = h.song;
        CHECK(audio(loaded) != dry);
        auto& eq = rack.bus[Master].add(Equalizer{});
        eq.enabled = true;
        for (int i = 0; i < 120; ++i) {
            eq.bands[2].hz = 200 + i;
            eq.bands[2].gainDb10 = -i;
        }
        CHECK(h.commit(loaded)); // Whole drag, not each intermediate movement.
        const auto edited = h.song;
        auto data = encode(edited);
        CHECK(decode(data,&schema) == edited && schema == 6);
        CHECK(edited.automation == initial.automation && edited.tracks == initial.tracks);
        CHECK(h.undo() && h.song == loaded);
        CHECK(h.undo() && h.song == initial && audio(h.song) == dry);
        CHECK(!h.undo());
        CHECK(h.redo() && h.song == loaded);
        CHECK(h.redo() && h.song == edited && audio(h.song) == audio(decode(data)));
        CHECK(!h.redo());
        rack.bus[Master].add(Compressor{}).ratio10 = -10;
        CHECK(!h.commit(edited) && h.song == edited);
        CHECK(h.undo());
        rack.instruments[0].bank = 0;
        rack.instruments[0].program = 0;
        CHECK(h.commit(loaded) && !h.redo());
        const auto edit = [&](std::string value, std::string replacement) {
            auto copy = data;
            auto where = copy.find(value);
            CHECK(where != copy.npos);
            copy.replace(where,value.size(),replacement);
            reject([&]{ decode(copy); });
        };
        edit("\"schema\":6","\"schema\":5");
        edit("\"eq\",100,[1","\"eq\",100,[-1");
        edit("-119","-0");
        edit("-119","-2147483649");
        edit("319,-119","0,900");
        edit("studies-1","/tmp/demo.sf2");
        std::cout << "v" << original << " -> v6, original notes and automation, one-step EQ undo and redo verified\n";
    }
}
