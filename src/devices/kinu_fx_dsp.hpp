// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "kinu_fx.hpp"
#include "fx_dsp.hpp"

namespace ayaori::devices {
// Per-stream patch processors. Construction and allocation happen away
// from the audio thread. No allocation, locks or disk access in process().
class KinuChain {
public:
    void prepare(const KinuFx&,int sampleRate);
    void reset() noexcept;
    void continueFrom(KinuChain& old) noexcept;
    void process(const ClockMap&,int first,int frames,float* audio) noexcept;
private:
    struct Drive {
        double gain,bias,offset,tone,cut,output;
        double previous[2]{},low[2]{},dc[2]{};
        void prepare(const KinuInsert&,int rate);
        void reset() noexcept;
        void continueFrom(const Drive&) noexcept;
        void process(float*,int count) noexcept;
    };
    struct Chorus {
        std::vector<std::array<float,2>> delay;
        double phase{},speed{},depth{},base{},width{};
        int cursor{},valid{};
        void prepare(const KinuInsert&,int rate);
        void reset() noexcept;
        void continueFrom(Chorus&) noexcept;
        float read(int channel,double at) const noexcept;
        void process(float*,int count) noexcept;
    };
    struct Processor {
        int id{},type{},mix{};
        double tone=1.,width=1.,low[2]{};
        std::variant<Eq,Drive,Chorus,Echo,Room,Comp> effect;
        void prepare(const KinuInsert&,int rate);
        void reset() noexcept;
        void continueFrom(Processor&) noexcept;
        void process(const ClockMap&,int first,int count,float* audio) noexcept;
    };
    int rate{};
    std::vector<Processor> active;
};
} // namespace ayaori::devices
