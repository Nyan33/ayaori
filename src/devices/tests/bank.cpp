// SPDX-License-Identifier: GPL-3.0-only
#include "check.hpp"
#include "../factory_bank.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>

using namespace ayaori::devices;
int main(int argc, char** argv) {
    auto data = factoryBank();
    auto font = SoundFont::parse(data);
    CHECK(font->name() == "Thread Studies");
    CHECK(font->presets().size()==2);
    const auto* silk = font->find(0,0);
    const auto* glass = font->find(1,7);
    CHECK(silk && glass && !font->find(0,7) && !font->find(1,0));
    CHECK(silk->name=="Silk" && glass->name=="Spun Glass");
    CHECK(silk->zones.size()==1 && glass->zones.size()==1);
    CHECK(silk->zones.front().matches(0,1) && glass->zones.front().matches(127,127));
    CHECK(!silk->zones.front().matches(60,0) && !glass->zones.front().matches(128,64));
    for (size_t n=0; n<data.size(); n+=19) {
        reject([&]{ SoundFont::parse({data.begin(), data.begin()+n}); });
    }
    auto corrupt = [&](std::string_view tag, size_t at, int n) {
        auto copy=data;
        auto found=std::search(copy.begin(),copy.end(),tag.begin(),tag.end());
        CHECK(found!=copy.end() && size_t(copy.end()-found)>at+8+size_t(n));
        std::fill_n(found+8+at,n,255);
        reject([&]{ SoundFont::parse(std::move(copy)); });
    };
    corrupt("ifil",0,2); corrupt("phdr",24,2); corrupt("pbag",4,2);
    corrupt("pgen",2,2); corrupt("ibag",4,2); corrupt("igen",30,2);
    corrupt("shdr",24,4); corrupt("shdr",32,4); corrupt("shdr",44,2);
    if (argc>1) {
        std::ofstream out(argv[1],std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), data.size());
        out.close(); CHECK(out && SoundFont::load(argv[1])->presets().size()==2);
    }
    if (argc>2) {
        auto real = SoundFont::load(argv[2]);
        std::cout << real->name() << ": " << real->presets().size() << " patches\n";
    }
    std::cout << "Bank selection, key/velocity ranges, damaged/truncated SF2 rejection passed\n";
}
