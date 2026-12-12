// SPDX-License-Identifier: GPL-3.0-only
#include "midi.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <ostream>
#include <string>
#include <tuple>
#include <vector>

namespace ayaori::midi {
namespace {
void big(std::ostream& out,int v,int count){
    while(count>0){--count;out.put(char((v>>(8*count))&255));}
}
struct Lane {
    std::string bytes;
    int previous=0;
    void variable(int n){
        if(n<0 || n>=0x10000000)throw std::runtime_error("MIDI delta out of range");
        for(int shift=21;shift;shift-=7)if(n>>shift)bytes+=char(0x80|((n>>shift)&0x7f));
        bytes+=char(n&127);
    }
    void at(int tick){variable(tick-previous);previous=tick;}
    void meta(int tick,int type,const std::string& data){
        at(tick);bytes+=char(0xff);bytes+=char(type);variable(int(data.size()));bytes+=data;
    }
    void finish(std::ostream& out,int ticks){
        meta(ticks,0x2f,{});out<<"MTrk";big(out,int(bytes.size()),4);out<<bytes;
    }
};
struct Mark{int tick,kind;std::string value;};
void conductor(std::ostream& out,const Song& song,int first,int end){
    Lane lane;
    lane.meta(0,3,"Conductor");
    std::vector<Mark> marks;
    auto meter=[&](int at,const Signature& m){
        marks.push_back({at-first,0x58,{char(m.numerator),char(std::countr_zero(unsigned(m.denominator))),24,8}});
    };
    meter(first,song.meter.at(first));
    for(auto& m:song.meter.points)if(m.tick>first&&m.tick<end)meter(m.tick,m);
    // SMF only carries stepped us/quarter. Integrate linear BPM segments and
    // bisect where a step would displace its midpoint by over 25 microseconds.
    // Carry integer rounding error between steps, avoiding cumulative drift.
    double residue=0;
    int last=-1;
    auto emitTempo=[&](int tick,int delta,double average){
        int value=int(std::lround(average+residue/delta));
        residue+=(average-value)*delta;
        if(last!=value){
            marks.push_back({tick-first,0x51,{char(value>>16),char((value>>8)&255),char(value&255)}});
            last=value;
        }
    };
    if(auto tempo=song.find(Tempo)){
        for(size_t i=1;i<tempo->keys.size();++i){
            auto a=tempo->keys[i-1],b=tempo->keys[i];
            int lo=std::max(a.tick,first),hi=std::min(b.tick,end);
            if(hi<=lo)continue;
            double slope=a.hold?0.:double(b.value-a.value)/(b.tick-a.tick);
            if(!slope){emitTempo(lo,hi-lo,60000000./a.value);continue;}
            auto mean=[&](int from,int to){
                double initial=a.value+(from-a.tick)*slope,difference=(to-from)*slope;
                return 60000000.*std::log1p(difference/initial)/difference;
            };
            auto subdivide=[&](auto& self,int from,int to)->void{
                auto avg=mean(from,to);int mid=(from+to)/2;
                if(mid>from && std::abs(mean(from,mid)-avg)*(mid-from)/PPQ>25.){
                    self(self,from,mid);self(self,mid,to);
                }else emitTempo(from,to-from,avg);
            };
            subdivide(subdivide,lo,hi);
        }
    }else emitTempo(first,end-first,60000000./song.bpm);
    std::stable_sort(marks.begin(),marks.end(),[](auto& a,auto& b){return a.tick<b.tick;});
    for(auto& m:marks)lane.meta(m.tick,m.kind,m.value);
    lane.finish(out,end-first);
}
void notes(std::ostream& out,const Song& song,int t,int first,int end){
    // Notes only. Never coerce an expressive slide into a channel-wide bend,
    // a second attack, or a program change on a receiving synth.
    struct Point{int tick,pitch,velocity,id;};
    std::vector<Point> events;
    forEachPlacedNote(song,t,[&](const Note& n,int tick,int length){
        int start=std::max(first,tick),stop=std::min(end,tick+length);
        if(start>=stop)return;
        events.push_back({start-first,n.pitch,n.velocity,n.id});
        events.push_back({stop-first,n.pitch,0,n.id});
    });
    std::sort(events.begin(),events.end(),[](auto& a,auto& b){
        return std::tuple(a.tick,a.velocity>0,a.pitch,a.id)<std::tuple(b.tick,b.velocity>0,b.pitch,b.id);
    });
    static constexpr int channels[]={9,0,1};
    static constexpr const char* names[]={"Drums","Bass","Lead"};
    Lane lane;
    lane.meta(0,3,names[t]);
    for(auto& e:events){
        lane.at(e.tick);
        lane.bytes+=char((e.velocity?0x90:0x80)|channels[t]);
        lane.bytes+=char(e.pitch);lane.bytes+=char(e.velocity);
    }
    lane.finish(out,end-first);
}
}
void write(std::ostream& out,const Song& song,const ExportSpec& opts){
    bool all=opts.source==Bus::Mix;
    out<<"MThd";big(out,6,4);big(out,1,2);big(out,all?4:2,2);big(out,PPQ,2);
    conductor(out,song,opts.first,opts.end);
    for(int t=0;t<3;++t)if(all||t==int(opts.source))notes(out,song,t,opts.first,opts.end);
}
}
