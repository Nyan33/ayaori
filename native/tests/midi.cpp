// SPDX-License-Identifier: GPL-3.0-only
#include "audio.hpp"
#include "midi.hpp"
using namespace qa;
namespace {
using Bytes=std::vector<uint8_t>;
Bytes make(const std::vector<Bytes>& tracks) {
    Bytes b{'M','T','h','d',0,0,0,6,0,uint8_t(tracks.size()>1),0,uint8_t(tracks.size()),0,120};
    for(auto& row:tracks) {
        b.insert(b.end(),{'M','T','r','k',0,0,0,uint8_t(row.size())});
        b.insert(b.end(),row.begin(),row.end());
    }
    return b;
}
void test(const Module& m) {
    Bytes lead{0,0x90,60,127,30,60,100,30,60,0,30,0xe0,127,127,
               30,0xb0,64,127,0,0x80,60,0,120,0xb0,64,0,0,0xff,0x2f,0};
    Bytes tempo{120,0xff,0x51,3,3,208,144,120,0xff,0x2f,0}; // 250000 us
    Bytes second{0,0x91,72,64,120,72,0,0,0xff,0x2f,0};
    auto data=make({tempo,lead,second});
    auto music=readMidi(data,*m.api);
    check(music.strikes==3 && music.steals==1 && music.lanes==3,"channel mapping");
    check(music.frames==60000,"tempo and tail");
    auto events=std::move(music.score).finish();
    check(events.size()==7 && events[2].kind==AY_OFF && events[2].frame==6000 &&
          events[3].kind==AY_ON && events[3].frame==6000,"same-key replacement");
    check(events[4].kind==AY_GLIDE && events[4].frame==18000 && events[4].value==62 &&
          events[4].id==events[3].id,"channel pitch bend");
    check(events[5].lane==1 && events[5].frame==24000 && events[6].lane==0 &&
          events[6].frame==36000,"sustain and stolen off");
    auto simple=readMidi(make({second}),*m.api,44100);
    check(simple.frames==44100 && simple.strikes==1,"format 0");
    auto invalid=[&](Bytes b){
        try {auto x=readMidi(b,*m.api);(void)x;}
        catch(const std::runtime_error&){return;}
        throw std::runtime_error("accepted malformed input");
    };
    for(size_t n=0;n<data.size();++n)invalid(Bytes(data.begin(),data.begin()+n));
    auto bad=data;bad[12]=0x80;invalid(bad);
    bad=data;bad[9]=2;invalid(bad);
    bad=data;bad.push_back(1);invalid(bad);
    bad=second;bad[1]=0x9f;invalid(make({bad}));
    invalid(make({{0,60,127,1,60,0,0,0xff,0x2f,0}}));
    invalid(make({{0,0x90,78,127,0,0xff,0x01,0,1,78,0,0,0xff,0x2f,0}}));
    invalid(make({{0,0xff,0x51,3,0,0,0,0,0xff,0x2f,0},second}));
    invalid(make({{0x81,0x80,0x80,0x80,0,0x90,60,127,0,0xff,0x2f,0}}));
    invalid(make({{0xff,0xff,0xff,0x7f,0x90,60,127,0,0xff,0x2f,0}}));
    invalid(make({{0,0x90,60,127,0,0xff,0x2f,0}}));
    invalid(make({{0,0x90,60,127,1,0x80,60,0}}));
    auto seq=readMidi(data,*m.api);
    NativeSource instrument(m,48000,std::move(seq.score));
    Audio out(2*seq.frames);
    for(U pos=0;pos<seq.frames;pos+=137) {
        check(instrument.render(out.data()+2*pos,std::min(137u,seq.frames-pos))==AY_OK,"MIDI render");
    }
    check(rms(out,1200,18700)>.001 && rms(out,28000,34000)>.001,"inaudible sustained notes");
    std::cout<<"MIDI type 0/1, tempo, running status, held bend, stolen off, rejected malformed streams\n";
}
}
int main(int argc,char** argv){return run(argc,argv,test);}
