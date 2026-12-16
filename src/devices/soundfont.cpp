// SPDX-License-Identifier: GPL-3.0-only
#include "soundfont.hpp"
#include "digest.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace ayaori::devices {
namespace {
using View = std::span<const uint8_t>;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
uint16_t word(View a, size_t i) {
    require(i <= a.size() && a.size() - i >= 2, "Truncated SoundFont word");
    return uint16_t(a[i] | (uint16_t(a[i+1]) << 8));
}
uint32_t dword(View a, size_t i) { return word(a, i) | (uint32_t(word(a, i+2)) << 16); }
std::string readName(View v) {
    std::string s;
    for (auto c : v) {
        if (!c || s.size() == 96) break;
        s.push_back(c < 32 || c > 126 ? '?' : char(c));
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
bool tagged(View v, std::string_view tag) {
    return v.size() >= 4 && std::equal(tag.begin(), tag.end(), v.begin());
}
View chunk(View v, std::string_view id, bool list = false) {
    View result;
    size_t count = 0;
    while (!v.empty()) {
        require(v.size() >= 8 && ++count < 8192, "Malformed SoundFont chunk table");
        const size_t n = dword(v, 4);
        require(n <= v.size() - 8 && (n & 1) <= v.size() - 8 - n, "Truncated SoundFont chunk");
        const View contents = v.subspan(8, n);
        if (list ? (tagged(v, "LIST") && tagged(contents, id)) : tagged(v, id)) {
            require(!result.data(), "Duplicate SoundFont chunk");
            result = list ? contents.subspan(4) : contents;
        }
        v = v.subspan(8 + n + (n & 1));
    }
    require(result.data(), "Missing required SoundFont chunk");
    return result;
}
struct Records {
    View data;
    size_t size;
    size_t count;
    Records(View list, std::string_view tag, size_t width)
        : data(chunk(list, tag)), size(width), count(data.size() / width) {
        require(count > 0 && count <= 65536 && data.size() % size == 0,
                "Invalid SoundFont record count");
    }
    View operator[](size_t i) const {
        require(i < count, "Bad SoundFont record index");
        return data.subspan(i * size, size);
    }
};
struct Zone {
    std::array<int, 61> value{};
    std::array<bool, 61> has{};
    int get(int key, int fallback = 0) const { return has[key] ? value[key] : fallback; }
    int low(int key) const { return get(key, 0x7f00) & 255; }
    int high(int key) const { return (get(key, 0x7f00) >> 8) & 255; }
};
struct Layer {
    Records info, bags, generators, mods;
    int bagOffset, link;
    explicit Layer(View list, bool preset)
        : info(list, preset ? "phdr" : "inst", preset ? 38 : 22),
          bags(list, preset ? "pbag" : "ibag", 4),
          generators(list, preset ? "pgen" : "igen", 4),
          mods(list, preset ? "pmod" : "imod", 10),
          bagOffset(preset ? 24 : 20), link(preset ? 41 : 53) {
        require(info.count >= 2 && bags.count >= 2 &&
                word(info[info.count - 1], bagOffset) == bags.count - 1 &&
                word(info[0], bagOffset) == 0, "Invalid SoundFont terminal record");
        for (size_t i = 1; i < info.count; ++i)
            require(word(info[i-1], bagOffset) <= word(info[i], bagOffset), "Unordered SoundFont zones");
        for (size_t i = 0; i < bags.count; ++i) {
            require(word(bags[i], 0) < generators.count && word(bags[i], 2) < mods.count,
                    "Bad SoundFont generator index");
            if (i) require(word(bags[i-1], 0) <= word(bags[i], 0) &&
                           word(bags[i-1], 2) <= word(bags[i], 2), "Unordered SoundFont generators");
        }
    }
    std::vector<Zone> read(size_t index) const {
        const int first = word(info[index], bagOffset);
        const int last = word(info[index+1], bagOffset);
        std::vector<Zone> result;
        Zone global;
        for (int i = first; i < last; ++i) {
            Zone zone = global;
            for (int j = word(bags[i], 0), end = word(bags[i+1], 0); j < end; ++j) {
                const auto generator = generators[j];
                const int key = word(generator, 0);
                if (key >= int(zone.value.size())) continue;
                const auto raw = word(generator, 2);
                zone.value[key] = (key == link || key == 43 || key == 44) ? int(raw) : int(int16_t(raw));
                zone.has[key] = true;
            }
            if (zone.has[link]) result.push_back(zone);
            else if (i == first) global = zone;
            else throw std::runtime_error("Missing SoundFont zone link");
        }
        return result;
    }
};
void add(SoundFont::Preset& patch, const Zone& p, const Zone& i,
         const Records& samples, size_t sampleCount) {
    using std::clamp;
    const int keyLo = std::max(i.low(43), p.low(43)), keyHi = std::min(i.high(43), p.high(43));
    const int velLo = std::max(i.low(44), p.low(44)), velHi = std::min(i.high(44), p.high(44));
    if (keyHi < keyLo || velHi < velLo) return;
    require(size_t(i.get(53)) + 1 < samples.count, "Missing SoundFont sample");
    const auto sample = samples[i.get(53)];
    const auto type = word(sample, 44);
    require(type == 1 || type == 2 || type == 4 || type == 8,
            "Unsupported SoundFont sample type (use uncompressed non-ROM SF2)");
    const auto offset = [&](int base, int fine, int coarse) {
        return int64_t(dword(sample, base)) + i.get(fine) + int64_t(i.get(coarse)) * 32768;
    };
    const int64_t first = offset(20, 0, 4), end = offset(24, 1, 12);
    const int64_t loopFirst = offset(28, 2, 45), loopEnd = offset(32, 3, 50);
    const auto rate = dword(sample, 36);
    require(first >= 0 && first + 1 < end && end <= int64_t(sampleCount) &&
            rate >= 400 && rate <= 384000, "Invalid SoundFont sample extent or rate");
    const int mode = i.get(54) & 3;
    if (mode == 1 || mode == 3)
        require(first <= loopFirst && loopFirst + 1 < loopEnd && loopEnd <= end,
                "SoundFont loop outside sample");
    const int root = i.get(58, -1) == -1 ? (sample[40] == 255 ? 60 : sample[40]) : i.get(58);
    require(root >= 0 && root <= 127, "Invalid SoundFont root key");
    auto gen = [&](int op, int defaultValue = 0) { return i.get(op, defaultValue) + p.get(op); };
    auto time = [&](int op) {
        return i.get(op) == -32768 ? -32768 : clamp(gen(op, -12000), -12000, 8000);
    };
    const int tuning = clamp(gen(51), -120, 120) * 100 + clamp(gen(52), -99, 99) + int8_t(sample[41]);
    const int defaultPan = type == 2 ? 500 : type == 4 ? -500 : 0;
    require(patch.zones.size() < 8192, "Too many zones in SoundFont patch");
    patch.zones.push_back({keyLo, keyHi, velLo, velHi, int(first), int(end),
        mode & 1 ? int(loopFirst) : int(first), mode & 1 ? int(loopEnd) : int(end),
        int(rate), root, tuning, clamp(gen(56,100),0,1200), mode,
        clamp(i.get(46,-1),-1,127), clamp(i.get(47,-1),-1,127), clamp(i.get(57),0,127),
        time(33), time(34), time(35), time(36), time(38), clamp(gen(37),0,1440),
        clamp(gen(39),-1200,1200), clamp(gen(40),-1200,1200),
        clamp(gen(17,defaultPan),-500,500), clamp(gen(48),0,1440)});
}
} // namespace

SoundFont::SoundFont(Bytes source) : file(std::move(source)) {
    const View raw(file);
    require(raw.size() >= 12 && raw.size() <= MaxFileBytes &&
            tagged(raw, "RIFF") && tagged(raw.subspan(8), "sfbk") &&
            dword(raw, 4) == raw.size() - 8, "Not a complete SF2 bank");
    const auto info = chunk(raw.subspan(12), "INFO", true);
    const auto version = chunk(info, "ifil");
    require(version.size() == 4 && word(version, 0) == 2, "Use SF2, not compressed SF3");
    label = readName(chunk(info, "INAM"));
    const auto samples = chunk(chunk(raw.subspan(12), "sdta", true), "smpl");
    require(!samples.empty() && samples.size() % 2 == 0, "Invalid PCM16 section");
    pcmOffset = size_t(samples.data() - file.data());
    const auto list = chunk(raw.subspan(12), "pdta", true);
    const Layer presets(list, true), instruments(list, false);
    const Records headers(list, "shdr", 46);
    std::vector<std::vector<Zone>> layers;
    for (size_t k = 0; k + 1 < instruments.info.count; ++k)
        layers.push_back(instruments.read(k));
    size_t pairs = 0;
    for (size_t k = 0; k + 1 < presets.info.count; ++k) {
        const auto record = presets.info[k];
        Preset patch{word(record,22), word(record,20), readName(record.first(20)), {}};
        require(patch.bank <= 16383 && patch.program <= 127, "Invalid SoundFont bank or patch");
        for (const auto& p : presets.read(k)) {
            require(size_t(p.get(41)) < layers.size(), "Missing SoundFont instrument");
            const auto& zones = layers[p.get(41)];
            pairs += zones.size();
            require(pairs <= 262144, "SoundFont bank exceeds zone budget");
            for (const auto& i : zones) add(patch, p, i, headers, samples.size() / 2);
        }
        if (!patch.zones.empty()) patches.push_back(std::move(patch));
    }
    hash = sha256(file);
    require(!patches.empty(), "No playable SoundFont preset");
    std::sort(patches.begin(), patches.end(), [](const Preset& a, const Preset& b) {
        return std::pair(a.bank, a.program) < std::pair(b.bank, b.program);
    });
    for (size_t i = 1; i < patches.size(); ++i)
        require(patches[i-1].bank != patches[i].bank || patches[i-1].program != patches[i].program,
                "Ambiguous SoundFont bank and patch");
}
SoundFont::Ptr SoundFont::parse(Bytes bytes) {
    return Ptr(new SoundFont(std::move(bytes)));
}
SoundFont::Ptr SoundFont::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    const std::streamoff n = in.tellg();
    require(n >= 12 && n <= std::streamoff(MaxFileBytes), "Cannot read SF2 bank or larger than 256 MiB");
    Bytes source(static_cast<size_t>(n));
    in.seekg(0);
    require(bool(in.read(reinterpret_cast<char*>(source.data()), n)), "Cannot read SF2 bank");
    auto bank=std::shared_ptr<SoundFont>(new SoundFont(std::move(source)));
    bank->original=std::filesystem::absolute(path);
    return bank;
}
SoundFont::Ptr SoundFont::unavailable(std::string digest,int bank,int program){
    require(digest.size()==64 && digest.find_first_not_of("0123456789abcdef")==digest.npos &&
            bank>=0 && bank<=16383 && program>=0 && program<=127,"Invalid SoundFont reference");
    auto empty=std::shared_ptr<SoundFont>(new SoundFont());
    empty->label="Missing SoundFont";
    empty->hash=std::move(digest);
    // An empty zone list produces silence at every velocity. Keeping the
    // real bank and program here also preserves the original rack state.
    empty->patches.push_back({bank,program,"Unavailable",{}});
    return empty;
}
const SoundFont::Preset* SoundFont::find(int bank, int program) const noexcept {
    const auto key = std::pair(bank, program);
    const auto i = std::lower_bound(patches.begin(), patches.end(), key,
        [](const Preset& p, const auto& k){ return std::pair(p.bank, p.program) < k; });
    return i != patches.end() && i->bank == bank && i->program == program ? &*i : nullptr;
}
} // namespace ayaori::devices
