// SPDX-License-Identifier: GPL-3.0-only
#include "room.hpp"
#include <algorithm>
#include <cmath>

namespace ayaori::devices {
void Room::Line::write(float value) noexcept {
    data[cursor] = std::abs(value) < 1e-22f ? 0.f : value;
    if (++cursor == int(data.size())) cursor = 0;
    valid = std::min(int(data.size()), valid+1);
}
void Room::prepare(const Reverb& r,int rate,bool dynamic) {
    reset();
    wet = r.enabled ? r.mix * .01f : 0;
    if (!active() && !dynamic) return;
    // Mutually prime lengths at the nominal rate. Force odd taps at other rates.
    constexpr int sizes[]{1399, 1559, 1753, 1951, 2029, 2417, 2689, 2917};
    for (int i = 0; i < 8; ++i) {
        const int n = int(std::lround(sizes[i] * (rate / 48000.))) | 1;
        lines[i].data.resize(n);
    }
    for(auto& line:pre)line.data.resize(((dynamic?150:r.preMs)*rate+500)/1000);
    retune(r,rate);
}
void Room::retune(const Reverb& r,int rate) noexcept {
    preFrames=(r.preMs*rate+500)/1000;
    wet=r.enabled?r.mix*.01f:0;
    damp=std::pow(r.damping*.009f,48000.f/rate);
    for(auto& line:lines)
        line.decay=float(std::pow(.001,(line.data.size()*1000.)/(rate*r.decayMs)));
}
void Room::reset() noexcept {
    for (auto& l : lines) l.reset();
    for (auto& l : pre) l.reset();
}

void Room::continueFrom(Room& old) noexcept {
    if (!active() || !old.active()) return;
    auto transfer = [](Line& next, Line& prev) {
        if (next.data.size() != prev.data.size()) return;
        next.data.swap(prev.data);
        next.valid = prev.valid;
        next.cursor = prev.cursor;
        next.filter = prev.filter;
    };
    for (size_t i=0;i<lines.size();++i) transfer(lines[i],old.lines[i]);
    for (size_t i=0;i<pre.size();++i) transfer(pre[i],old.pre[i]);
}

void Room::process(float* data, int frames) noexcept {
    if (!active()) return;
    constexpr float norm = .3535533905932738f; // 1/sqrt(8)
    for (int i=0; i<frames*2; i+=2) {
        float input[2]{data[i], data[i+1]};
        if (!pre[0].data.empty()) {
            for (int k = 0; k < 2; ++k) {
                if(preFrames)input[k]=pre[k].tap(preFrames);
                pre[k].write(data[i+k]);
            }
        }
        float x[8];
        for (int j=0; j<8; ++j) {
            auto& line = lines[j];
            const float delayed = line.read();
            line.filter = std::lerp(delayed,line.filter,damp);
            if (std::abs(line.filter) < 1e-22f) line.filter = 0;
            x[j] = line.filter;
        }
        const float left = .5f * (x[0] + x[5] - x[2] + x[7]);
        const float right = .5f * (x[1] + x[4] + x[3] - x[6]);
        // In-place Walsh-Hadamard scatter; no energy growth after normalization.
        for (int width = 1; width <= 4; width *= 2) {
            for (int base = 0; base < 8; base += width*2) {
                for (int k = base; k < base + width; ++k) {
                    const float a = x[k], b = x[k+width];
                    x[k] = a+b;
                    x[k+width] = a-b;
                }
            }
        }
        for (int j=0; j<8; ++j)
            lines[j].write(.5f * input[j&1] + norm * lines[j].decay * x[j]);
        data[i] = std::lerp(data[i],left,wet);
        data[i+1] = std::lerp(data[i+1],right,wet);
    }
}
} // namespace ayaori::devices
