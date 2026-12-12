// SPDX-License-Identifier: GPL-3.0-only
#include "factory_bank.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

namespace ayaori::devices {
namespace {
struct Writer {
    SoundFont::Bytes bytes;
    void put(int value, int width = 2) {
        for (int i = 0; i < width; ++i) bytes.push_back(uint8_t(uint32_t(value) >> (8*i)));
    }
    void text(std::string_view s, size_t width) {
        const auto n = std::min(s.size(), width);
        bytes.insert(bytes.end(), s.begin(), s.begin() + n);
        bytes.resize(bytes.size() + width - n, 0);
    }
    void chunk(std::string_view id, const Writer& contents) {
        text(id, 4);
        put(int(contents.bytes.size()), 4);
        bytes.insert(bytes.end(), contents.bytes.begin(), contents.bytes.end());
        if (contents.bytes.size() & 1) bytes.push_back(0);
    }
    void stringChunk(std::string_view id, std::string_view value) {
        Writer w; w.text(value, (value.size()+2) & ~size_t(1)); chunk(id, w);
    }
};
}

SoundFont::Bytes factoryBank() {
    Writer riff, bank, info, version, samples, pcm, tables;
    bank.text("sfbk",4); info.text("INFO",4); version.put(2); version.put(1);
    info.chunk("ifil", version); info.stringChunk("isng","EMU8000");
    info.stringChunk("INAM","Thread Studies");
    info.stringChunk("ICOP","Original procedural samples, GPL-3.0-only");
    bank.chunk("LIST",info);
    // Each loop spans 11 exact cycles at A4. Guard samples before and
    // after the loop preserve the waveform for interpolation.
    constexpr int period = 1200, rate = 48000, guard = 32, length = period + guard*2;
    samples.text("sdta",4);
    for (int sample=0; sample<2; ++sample) {
        for (int i=0; i<length; ++i) {
            double phase = 2*std::numbers::pi * 11 * (i-guard)/period;
            double x = sample == 0 ? std::sin(phase)
                : .64 * std::sin(phase) + .21 * std::sin(phase*2) + .12 * std::sin(phase*5);
            pcm.put(int(std::lround(24000*x)));
        }
        for (int j=0; j<46; ++j) pcm.put(0);
    }
    samples.chunk("smpl",pcm); bank.chunk("LIST",samples);
    Writer phdr, pbag, pmod, pgen, inst, ibag, imod, igen, shdr;
    for (int p=0; p<2; ++p) {
        const std::string_view name = p == 0 ? "Silk" : "Spun Glass";
        phdr.text(name,20); phdr.put(p ? 7 : 0); phdr.put(p ? 1 : 0); phdr.put(p); phdr.text("",12);
        pbag.put(p); pbag.put(0); pgen.put(41); pgen.put(p);
        inst.text(name,20); inst.put(p);
        ibag.put(int(igen.bytes.size()/4)); ibag.put(0);
        auto gen = [&](int key, int value) { igen.put(key); igen.put(value); };
        gen(43,0x7f00); gen(44,0x7f01); gen(34,-9000);
        gen(36,-1200); gen(37,p ? 50 : 0); gen(38,-3600); gen(54,1); gen(53,p);
        const int start = p*(length+46);
        shdr.text(name,20); shdr.put(start,4); shdr.put(start+length,4);
        shdr.put(start+guard,4); shdr.put(start+guard+period,4); shdr.put(rate,4);
        shdr.put(69,1); shdr.put(0,1); shdr.put(0); shdr.put(1);
    }
    phdr.text("EOP",20); phdr.put(0); phdr.put(0); phdr.put(2); phdr.text("",12);
    pbag.put(2); pbag.put(0); pgen.put(0,4); pmod.text("",10);
    inst.text("EOI",20); inst.put(2);
    ibag.put(int(igen.bytes.size()/4)); ibag.put(0);
    igen.put(0,4); imod.text("",10); shdr.text("EOS",46);
    tables.text("pdta",4); tables.chunk("phdr",phdr); tables.chunk("pbag",pbag);
    tables.chunk("pmod",pmod); tables.chunk("pgen",pgen); tables.chunk("inst",inst);
    tables.chunk("ibag",ibag); tables.chunk("imod",imod); tables.chunk("igen",igen);
    tables.chunk("shdr",shdr); bank.chunk("LIST",tables); riff.chunk("RIFF",bank);
    return std::move(riff.bytes);
}
} // namespace ayaori::devices
