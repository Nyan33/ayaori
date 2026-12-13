// SPDX-License-Identifier: GPL-3.0-only
#include "audio.hpp"
#include "aychip.hpp"
#include "source.hpp"
#include "engine.hpp"
using namespace qa;
using namespace aychip;
static void test(const Module& m) {
    auto& api=*m.api;
    constexpr U rate=48000;
    bool nes=api.lane_count==5;
    Instance s(m,rate);
    // Compare stationary lanes before and after a simultaneous voice glides.
    auto slide=render(s,48000,{on(0,57),on(1,64,0,2),glide(0,9600,19200,69)}, {63,1,128,255});
    auto moved=peak(slide,rate,440,32000,48000);
    auto stationary=peak(slide,rate,329.63,32000,48000);
    std::cout<<api.name<<" slide "<<peak(slide,rate,220,1500,9100)<<" to "<<moved
             <<" Hz; other lane "<<stationary<<" Hz\n";
    check(std::abs(moved-440)<1 && std::abs(stationary-329.63)<1,"voice independence");
    check(magnitude(slide,rate,220,32000,48000)<.01,"old pitch lingered");
    check(magnitude(slide,rate,311.13,18000,20400)>.015,"glide midpoint isn't semitone-linear");
    for(U lane=0;lane<api.lane_count;lane++) {
        api.reset(s.data);
        if(api.lanes[lane].flags&AY_PITCH) {
            auto out=render(s,19000,{on(lane,60),glide(lane,2000,4000,69)});
            check(std::abs(peak(out,rate,440,7400)-440)<1,"pitch capability");
        } else {
            auto e=glide(lane,0,4000,69);
            float out[2]{};
            check(api.render(s.data,out,1,&e,1)==AY_INVALID,"unsupported glide");
        }
    }
    ayaori::Song song;
    check(song.create(ayaori::Tempo),"tempo");
    song.automation.back().keys={{0,120,false},{1920,180,true},{ayaori::SongTicks,180,true}};
    auto clock=ayaori::timeline(song,rate);
    Score notes;
    auto id=notes.note(0,57,1,0,clock.frame(3000));
    notes.glide(0,id,69,clock.frame(480),clock.frame(1440));
    auto timed=std::move(notes).finish();
    check(int(timed[1].duration)==clock.frame(1440)-clock.frame(480),"tempo glide");
    set(s,0,length,3);set(s,0,speed,5);set(s,0,loop,2);
    set(s,0,arp+1,12);set(s,0,arp+2,7);
    auto sequence=render(s,48000,{on(0,57)},{55,128,256});
    int j=0;
    for(double expected:{220.,440.,329.63,440.,329.63}) {
        U first=U(j++)*9600;
        check(std::abs(peak(sequence,rate,expected,first+1200,first+9500)-expected)<1,"macro loop");
    }
    set(s,0,loop,0);set(s,0,volume+2,0);
    auto hold=render(s,48000,{on(0,57)});
    check(rms(hold,24000)<.001,"macro hold");
    set(s,0,volume+2,15);
    auto held=render(s,48000,{on(0,57)});
    check(std::abs(peak(held,rate,329.63,34000)-329.63)<1,"held last pitch");
    if(nes) {
        set(s,0,color,0);
        auto duty=render(s,12000,{on(0,57)});
        check(!std::equal(duty.begin(),duty.end(),held.begin()),"duty macro");
    } else {
        patch(s,0,2);set(s,0,length,2);set(s,0,speed,5);set(s,0,color+1,7);
        auto accent=render(s,24000,{on(0,57)});
        set(s,0,color+1,1);
        auto reduced=render(s,24000,{on(0,57)});
        check(accent!=reduced && std::equal(accent.begin(),accent.begin()+2*9600,reduced.begin()),"feedback macro");
    }
    std::cout<<"Timed glide "<<timed[1].duration<<" samples; step loop, hold, timbre OK\n";
}
int main(int argc,char** argv){return run(argc,argv,test);}
