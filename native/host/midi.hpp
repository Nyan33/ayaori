// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "source.hpp"
#include <array>
#include <limits>

// Deliberately bounded SMF 0/1 input. No synth dispatch, module selection,
// file access, vendor SysEx processing or allocation on the audio thread.
namespace ay {
constexpr uint32_t maxMidiBytes=2u*1024*1024;
struct Performance {
    Score score;
    uint32_t frames{},strikes{},steals{},lanes{},ignored{};
};
namespace smf {
using U=uint32_t;
struct Cursor {
    std::span<const uint8_t> bytes;
    Cursor get(size_t n) {
        check(n<=bytes.size(),"truncated MIDI");
        Cursor part{bytes.first(n)};
        bytes=bytes.subspan(n);
        return part;
    }
    U byte(){return get(1).bytes[0];}
    U big(U width) {
        U v=0;
        while(width--)v=(v<<8)|byte();
        return v;
    }
    U vlq() {
        U value=0;
        for(int i=0;i<4;i++) {
            U b=byte();value=(value<<7)|(b&127);
            if(!(b&128)) return value;
        }
        throw std::runtime_error("MIDI variable length exceeds four bytes");
    }
};
struct Token {U tick,status,a{},b{};};
inline void track(Cursor in,std::vector<Token>& events,U& ignored,U& budget) {
    U tick=0,last=0;
    while(!in.bytes.empty()) {
        check(budget>0,"MIDI event limit exceeded");--budget;
        U delta=in.vlq();
        check(delta<=UINT32_MAX-tick,"MIDI tick overflow");tick+=delta;
        U status=in.byte();
        if(status>=0xf0) {
            last=0;
            check(status==0xff || status==0xf0 || status==0xf7,"invalid SMF status");
            U meta=status==0xff?in.byte():0;
            auto data=in.get(in.vlq());
            if(meta==0x2f) {
                check(data.bytes.empty() && in.bytes.empty(),"invalid end of track");
                events.push_back({tick,0xff});return;
            }
            if(meta==0x51) {
                check(data.bytes.size()==3,"invalid tempo event");
                auto tempo=data.big(3);check(tempo!=0,"zero tempo");
                events.push_back({tick,0x100,tempo});
            }
            if(status!=0xff) ++ignored;
            continue;
        }
        U a=status;
        if(status&128) {last=status;a=in.byte();}
        else {check(last!=0,"missing running status");status=last;}
        U kind=status>>4;
        U b=kind==12 || kind==13?0:in.byte();
        check(a<128 && b<128,"invalid channel data");
        if(kind==8 || kind==9 || kind==14 ||
           (kind==11 && (a==64 || a==120 || a==123))) events.push_back({tick,status,a,b});
        else ++ignored;
    }
    throw std::runtime_error("missing end of track");
}
struct Lane {
    struct Bend {U at;float key;};
    U pressed[128]{},released[128]{},key{},serial{},start{};
    float pitch{},velocity{},bend{};
    bool sustain{},deferred{};
    std::vector<Bend> changes;
    void close(Performance& p,U i,U now) {
        if(serial && now>start) {
            auto id=p.score.note(i,pitch,velocity,start,now);
            ++p.strikes;p.lanes|=1u<<i;
            for(auto& c:changes) if(c.at<now) p.score.glide(i,id,c.key,c.at,c.at+1);
        }
        changes.clear();serial=0;deferred=false;
    }
    float target() const {return std::clamp(float(key)+bend,0.f,127.f);}
    void feed(Performance& p,Token e,U i,U now,bool pitched) {
        U kind=e.status>>4;
        if(kind==9 && e.b) {
            if(serial && !deferred)++p.steals;
            close(p,i,now);
            key=e.a;serial=++pressed[key];start=now;
            pitch=target();velocity=float(e.b)/127.f;
        } else if(kind==8 || kind==9) {
            if(released[e.a]<pressed[e.a]) {
                // A late off from a stolen note must not kill its replacement.
                if(++released[e.a]==serial && key==e.a) {
                    if(sustain)deferred=true;else close(p,i,now);
                }
            }
        } else if(kind==14) {
            if(!pitched){++p.ignored;return;}
            int d=int((e.b<<7)|e.a)-8192;
            bend=float(d)*2.f/(d<0?8192.f:8191.f);
            if(serial) {
                if(now==start) pitch=target();
                else if(!changes.empty() && changes.back().at==now)changes.back().key=target();
                else changes.push_back({now,target()});
            }
        } else if(e.a==64) {
            sustain=e.b>=64;
            if(deferred && !sustain)close(p,i,now);
        } else {
            // Gate the hardware lane; the chip's own release may still ring.
            close(p,i,now);std::copy_n(pressed,128,released);
        }
    }
};
}
inline Performance readMidi(std::span<const uint8_t> bytes,const AyApi& api,uint32_t rate=48000) {
    using namespace smf;
    check(bytes.size()<=maxMidiBytes && rate>=8000 && rate<=192000,"MIDI size/rate limit");
    check(api.lane_count>0 && api.lane_count<=AY_MAX_LANES,"invalid MIDI lane count");
    Cursor in{bytes};
    check(in.big(4)==0x4d546864 && in.big(4)==6,"expected MThd");
    U format=in.big(2),tracks=in.big(2),division=in.big(2);
    check((format==0 && tracks==1) || (format==1 && tracks && tracks<=64),"expected MIDI type 0 or 1");
    check(division && division<0x8000,"expected PPQ timing, not SMPTE");
    std::vector<Token> tokens;
    Performance p;
    U budget=200000;
    while(tracks--) {
        check(in.big(4)==0x4d54726b,"expected MTrk");
        track(in.get(in.big(4)),tokens,p.ignored,budget);
    }
    check(in.bytes.empty(),"trailing SMF bytes");
    std::stable_sort(tokens.begin(),tokens.end(),[](auto a,auto b){return a.tick<b.tick;});
    std::array<Lane,AY_MAX_LANES> lane{};
    U tick=0,tempo=500000;
    // Keep fractions across tempo boundaries. Bound before multiplication,
    // including the largest allowed PPQ, tempo and sample rate.
    const uint64_t denominator=uint64_t(division)*1000000;
    const uint64_t limit=denominator*rate*300;
    uint64_t phase=0;
    for(auto e:tokens) {
        const uint64_t slope=uint64_t(tempo)*rate;
        check(e.tick-tick<=(limit-phase)/slope,"MIDI exceeds five minutes");
        phase+=(e.tick-tick)*slope;tick=e.tick;
        p.frames=U((phase+denominator/2)/denominator);
        if(e.status==0x100){tempo=e.a;continue;}
        if(e.status==0xff)continue;
        U i=e.status&15;
        if(i>=api.lane_count) {
            check((e.status>>4)!=9 || !e.b,"note on a MIDI channel outside this chip; remap channels");
            ++p.ignored;continue;
        }
        lane[i].feed(p,e,i,p.frames,api.lanes[i].flags&AY_PITCH);
    }
    for(U i=0;i<api.lane_count;i++)lane[i].close(p,i,p.frames);
    check(p.strikes>0,"MIDI contains no audible-duration notes");
    p.frames+=rate/2; // bounded release tail
    return p;
}
}
