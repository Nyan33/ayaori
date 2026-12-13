// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "source.hpp"
#include "engine.hpp"

namespace ay {
// Bridge for the unmodified v1/v2 prototype session, before the device rack.
// Replace exactly one monophonic lane on one track, keeping all other tracks.
class SongRender {
    ayaori::Plan plan;
    int track;
    float gain;
    NativeSource source;
    static Score prepare(const ayaori::Song& song,ayaori::Plan& plan,int track,uint32_t lane) {
        auto& t=song.tracks.at(track);
        Score score;
        for(int i=0;i<2;++i) for(auto& note:t.clips[i].notes) {
            auto tick=i*ayaori::ClipTicks+note.tick;
            score.note(lane,float(note.pitch),note.velocity/127.f,
                       plan.clock.frame(tick),plan.clock.frame(tick+note.length));
        }
        std::erase_if(plan.tones,[track](auto& t){return t.track==track;});
        return score;
    }
public:
    SongRender(const Module& m,const ayaori::Song& song,int index,uint32_t lane,int rate,
               std::span<const uint8_t> state):
        plan(ayaori::compile(song,rate)),track(index),
        gain(song.tracks.at(index).mute ? 0.f : song.tracks.at(index).gain*.01f),
        source(m,rate,prepare(song,plan,index,lane),state) {}
    uint32_t length() const {return uint32_t(plan.frames);}
    void restart() noexcept {source.restart();}
    int32_t render(float* out,uint32_t frames) noexcept {
        uint32_t first=source.frame();
        if(!out || !frames || first>length() || frames>length()-first || frames>AY_MAX_BLOCK) return AY_INVALID;
        float solo[2*AY_MAX_BLOCK];
        int32_t rc=source.render(solo,frames);
        if(rc!=AY_OK) {std::fill_n(out,2*frames,0.f);return rc;}
        ayaori::render(plan,int(first),int(frames),out);
        auto& curve=plan.gains[track];
        const ayaori::GainTick* knot=nullptr;
        if(!curve.empty()) {
            auto it=std::upper_bound(curve.begin(),curve.end(),int(first),
                [](int f,const auto& p){return f<p.first;});
            knot=&*(it-1);
        }
        for(uint32_t i=0;i<frames;i++) {
            float g=gain;
            if(knot) {
                auto p=int(first+i);
                if(p>=knot[1].first) ++knot;
                g=knot->gain+(p-knot->first)*knot->slope;
            }
            for(uint32_t c=0;c<2;c++) out[2*i+c]+=g*solo[2*i+c];
        }
        return AY_OK;
    }
};
}
