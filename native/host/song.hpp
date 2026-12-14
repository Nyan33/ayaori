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
        Score score;
        ayaori::forEachPlacedNote(song,track,[&](const auto& note,int tick,int length){
            score.note(lane,float(note.pitch),note.velocity/127.f,
                       plan.clock.frame(tick),plan.clock.frame(tick+length));
        });
        plan.active[track]=false; // leave immutable voice indices intact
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
        ayaori::GainCursor curve(plan.gains[track],plan.clock);
        for(uint32_t i=0;i<frames;i++) {
            const float g=curve ? curve.at(int(first+i)) : gain;
            for(uint32_t c=0;c<2;c++) out[2*i+c]+=g*solo[2*i+c];
        }
        return AY_OK;
    }
};
}
