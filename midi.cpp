// SPDX-License-Identifier: GPL-3.0-only
#include "midi.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <ostream>
#include <string>
#include <tuple>
#include <vector>
#include <string_view>

namespace ayaori::midi {
namespace {
void big(std::ostream& out,uint32_t v,int count){
    while(count>0){--count;out.put(char((v>>(8*count))&255));}
}
// Measure each track once, then emit it forward. No seeking, holding all
// events/bytes, or copying a duration-sized MIDI track into the output.
struct Lane {
    std::ostream* out;
    ExportMonitor* monitor;
    uint64_t bytes=0;
    int previous=0;
    void put(int byte) {
        ++bytes;
        if(out)out->put(char(byte));
    }
    void variable(int n){
        if(n<0 || n>=0x10000000)throw std::runtime_error("MIDI delta out of range");
        for(int shift=21;shift;shift-=7)if(n>>shift)put(0x80|((n>>shift)&0x7f));
        put(n&127);
    }
    void at(int tick) {
        if(monitor && monitor->cancel.load(std::memory_order_relaxed))throw ExportCancelled{};
        variable(tick-previous);previous=tick;
    }
    void meta(int tick,int type,std::string_view data) {
        at(tick);put(0xff);put(type);variable(int(data.size()));
        bytes+=data.size();
        if(out && !data.empty())out->write(data.data(),std::streamsize(data.size()));
    }
};
void conductor(Lane& lane,const Song& song,int first,int end){
    lane.meta(0,3,"Conductor");
    auto meter=[&](int at,const Signature& m){
        const char data[]{char(m.numerator),char(std::countr_zero(unsigned(m.denominator))),24,8};
        lane.meta(at-first,0x58,{data,sizeof data});
    };
    meter(first,song.meter.at(first));
    const auto& markers=song.meter.points;
    auto next=std::upper_bound(markers.begin(),markers.end(),first,
        [](int tick,const Signature& m){return tick<m.tick;});
    auto metersUntil=[&](int tick){
        while(next!=markers.end() && next->tick<=tick) {
            meter(next->tick,*next);
            ++next;
        }
    };
    // SMF only carries stepped us/quarter. Carry rounding error between
    // steps, limiting even a constant hold to <=8 us of accumulated error.
    constexpr int maxSpan=16*PPQ;
    double residue=0;
    int last=-1;
    auto emitTempo=[&](int tick,int delta,double average){
        const int value=int(std::lround(average+residue/delta));
        residue+=(average-value)*delta;
        if(last!=value){
            metersUntil(tick);
            const char data[]{char(value>>16),char((value>>8)&255),char(value&255)};
            lane.meta(tick-first,0x51,{data,sizeof data});
            last=value;
        }
    };
    auto held=[&](int lo,int hi,int bpm){
        for(int tick=lo;tick<hi;tick+=maxSpan)
            emitTempo(tick,std::min(maxSpan,hi-tick),60000000./bpm);
    };
    if(auto tempo=song.envelope(Tempo)){
        for(size_t i=1;i<tempo->keys.size();++i){
            auto a=tempo->keys[i-1],b=tempo->keys[i];
            int lo=std::max(a.tick,first),hi=std::min(b.tick,end);
            if(hi<=lo)continue;
            double slope=a.hold?0.:double(b.value-a.value)/(b.tick-a.tick);
            if(!slope){held(lo,hi,a.value);continue;}
            // Integrate the ramp, bisecting where its midpoint would be
            // displaced by more than 25 microseconds.
            auto mean=[&](int from,int to){
                double initial=a.value+(from-a.tick)*slope,difference=(to-from)*slope;
                return 60000000.*std::log1p(difference/initial)/difference;
            };
            auto subdivide=[&](auto& self,int from,int to)->void{
                auto avg=mean(from,to);int mid=(from+to)/2;
                if(to-from>maxSpan || (mid>from && std::abs(mean(from,mid)-avg)*(mid-from)/PPQ>25.)){
                    self(self,from,mid);self(self,mid,to);
                }else emitTempo(from,to-from,avg);
            };
            subdivide(subdivide,lo,hi);
        }
        // A selected silent range may start past the last automation key.
        held(std::max(first,tempo->end),end,tempo->keys.back().value);
    }else held(first,end,song.bpm);
    metersUntil(end-1);
}
void notes(Lane& lane,const Song& song,int t,int channel,int first,int end){
    // Notes only. Never coerce an expressive slide into a channel-wide bend,
    // a second attack, or a program change on a receiving synth.
    struct Point{int tick,pitch,velocity,id;};
    std::vector<Point> events;
    const auto& clips=song.tracks[t].clips;
    events.reserve(2*std::max(clips[0].notes.size(),clips[1].notes.size()));
    int origin=-1;
    lane.meta(0,3,exportTrackName(song,t));
    auto flush=[&]{
        std::sort(events.begin(),events.end(),[](auto& a,auto& b){
            return std::tuple(a.tick,a.velocity>0,a.pitch,a.id)<std::tuple(b.tick,b.velocity>0,b.pitch,b.id);
        });
        for(const auto& e:events){
            lane.at(e.tick);
            lane.put((e.velocity?0x90:0x80)|channel);
            lane.put(e.pitch);lane.put(e.velocity);
        }
        events.clear();
    };
    // Every note ends by its source-repeat boundary, so each pass can be
    // sorted independently. Its final offs precede the next pass's ons.
    forEachPlacedNote(song,t,[&](const Note& n,int tick,int length){
        const int start=std::max(first,tick),stop=std::min(end,tick+length);
        if(origin!=tick-n.tick) {
            flush();
            origin=tick-n.tick;
        }
        if(events.size()>2*MaxNotes-2)throw std::runtime_error("MIDI source is too dense");
        events.push_back({start-first,n.pitch,n.velocity,n.id});
        events.push_back({stop-first,n.pitch,0,n.id});
    },first,end);
    flush();
}
}
void write(std::ostream& out,const Song& song,const ExportSpec& opts,ExportMonitor* monitor){
    static_assert(MaxTracks<=16,"A wider project needs multiple MIDI ports");
    const bool all=opts.source==Bus::Mix;
    const int tracks=all?1+song.trackCount():2;
    const int first=opts.first,end=opts.end?opts.end:song.endTick();
    int done=0;
    out<<"MThd";big(out,6,4);big(out,1,2);big(out,tracks,2);big(out,PPQ,2);
    auto track=[&](auto emit){
        Lane measure{nullptr,monitor};
        emit(measure);measure.meta(end-first,0x2f,{});
        if(measure.bytes>UINT32_MAX)throw std::runtime_error("MIDI track is too large");
        out<<"MTrk";big(out,uint32_t(measure.bytes),4);
        Lane data{&out,monitor};
        emit(data);data.meta(end-first,0x2f,{});
        if(data.bytes!=measure.bytes)throw std::runtime_error("MIDI size mismatch");
        if(monitor)monitor->report(++done*999/tracks);
    };
    track([&](Lane& lane){conductor(lane,song,first,end);});
    // Keep channel 10 for the first drum generator. In a fully melodic
    // 16-track project only the final instrument needs this channel.
    // Allocate before filtering the selected track so its channel is stable.
    int drums=-1;
    for(int t=0;t<MaxTracks;++t) {
        const auto& tr=song.tracks[t];
        if(tr.active && tr.source(t)==0 && !tr.external.binding && !tr.ay.binding &&
           !tr.sample.data && !song.rack.instruments[t].enabled &&
           !song.rack.instruments[t].midiPort){drums=t;break;}
    }
    int next=0;
    for(int t=0;t<MaxTracks;++t){
        if(!song.tracks[t].active)continue;
        if(next==9)++next;
        const int channel=t==drums || next==16 ? 9 : next++;
        if(all || t==int(opts.source))
            track([&](Lane& lane){notes(lane,song,t,channel,first,end);});
    }
}
}
