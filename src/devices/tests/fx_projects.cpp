// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../studies.hpp"
#include "check.hpp"
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main(int argc,char** argv) {
    for (auto name : {"v4.ayaori","v4-slides.ayaori"}) {
        int version=0;
        auto old=readSong(name,&version);
        CHECK(version==4);
        if (std::string_view(name)=="v4.ayaori") CHECK(old==studies());
        const auto text=encode(old);
        auto copy=decode(text,&version);
        CHECK(copy==old && version==6 && encode(copy)==text);
        if (argc>1) writeWav(compile(copy),std::filesystem::path(argv[1])/(std::string(name)+".wav"));
        std::cout << name << " -> v6: identical instrument, notes, expression, routing and controls\n";
    }
    auto h=History{};
    h.song=studies();
    const auto initial=h.song;
    auto& fx=h.song.rack.bus[0];
    for (int i=0;i<10;++i) {
        const auto id=fx.append(Fx::Delay);
        CHECK(id==i+1);
        fx.get<Delay>(id).feedback=10+i;
    }
    CHECK(h.commit(initial));
    const auto added=h.song;
    auto* a=fx.find(6);
    for (int mix=99;mix>=30;--mix) a->mix=mix;
    CHECK(h.commit(added));
    const auto dragged=h.song;
    CHECK(h.undo() && h.song==added);
    CHECK(h.redo() && h.song==dragged);
    fx.find(7)->power(false);
    CHECK(fx.move(6,7));
    CHECK(h.commit(dragged));
    const auto final=h.song;
    CHECK(fx.remove(7) && h.commit(final));
    CHECK(h.undo() && h.song==final);
    int version=0;
    const auto data=encode(final);
    CHECK(decode(data,&version)==final && version==6);
    CHECK(fx.find(6)->mix==30 && !fx.find(7)->enabled() && fx.index(6)==7);
    auto refuse=[&](std::string a,std::string b) {
        auto bad=data;
        const auto p=bad.find(a);
        CHECK(p!=bad.npos);
        bad.replace(p,a.size(),b);
        reject([&]{decode(bad);});
    };
    refuse("[11,10,[1,","[11,17,[1,");
    refuse("[11,10,[1,","[10,10,[1,");
    refuse("[11,10,[1,","[11,10,[2,");
    refuse("\"delay\",30","\"delay\",101");
    refuse("\"delay\",30","\"delay\",-1");
    refuse("\"delay\",30","\"not-a-plugin\",30");
    refuse("\"delay\",30","\"../external.dll\",30");
    reject([&]{decode(data.substr(0,data.size()-9));});
    CHECK(h.song==final && data.find("slotMask")==data.npos);
    auto& master=h.song.rack.bus[Master];
    master={};
    const int id=master.insertAtRow(9,Fx::Limiter);
    CHECK(id && master.count==1 && master.row(0)==9 && h.commit(final));
    const auto spaced=encode(h.song);
    const auto offset=spaced.find("\"slotMask\":512");
    CHECK(offset!=spaced.npos && decode(spaced,&version)==h.song && version==18);
    auto wrongSchema=spaced;wrongSchema.replace(wrongSchema.find("18"),2,"17");
    reject([&]{decode(wrongSchema);});
    for(const auto* bad:{"0","-1","1","513","65536"}){
        auto invalid=spaced;invalid.replace(offset+11,3,bad);
        reject([&]{decode(invalid);});
    }
    CHECK(h.undo() && h.song==final && h.redo() && encode(h.song)==spaced);
    std::cout << "Ten delays, seven rejected edits and truncation, whole drag undo, remove undo and ID roundtrip\n";
}
