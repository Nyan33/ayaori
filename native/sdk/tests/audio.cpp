// SPDX-License-Identifier: GPL-3.0-only
#include "check.hpp"
using namespace tests;
namespace {
void exercise(const Module& reed,const Module& trim){
    Notes notes;
    auto a=notes.midi(11,0x90,60,90),b=notes.midi(27,0x90,60,91);
    check(a!=b && a && b && notes.midi(33,0x90,60,0)==a && notes.midi(40,0x80,60,42)==b,"MIDI FIFO");
    check(!notes.midi(42,0x80,60,1),"stale off");
    reject([&]{notes.midi(1,0x90,64,100);});
    reject([]{Notes n;n.midi(0,0x90,60,127);n.midi(0,0x80,60,0);});
    reject([&]{notes.midi(77,0xb0,1,99);});
    reject([&]{notes.midi(77,0x90,128,100);});
    reject([&]{Schedule x(trim.api(),score());});
    reject([&]{Schedule x(reed.api(),Events(257,panic(0)));});
    Events edits{automate(0,3001,1),automate(0,3002,1),automate(0,3003,0),
                 automate(257,3001,.25f),automate(1001,3002,.5f),automate(2214,3003,1)};
    for(uint32_t rate:{8000,44100,48000,96000,192000}){
        Instance r(reed,rate),t(trim,rate),bypass(trim,rate);
        Chain x(r,t,score(),edits),y(r,bypass,score());
        x.restart();auto pcm=render(x,5120);
        y.restart();auto dry=render(y,5120);
        bool changed=false;
        for(uint32_t i=0;i<5120;i++){
            float sign=i>=2214?-1.f:1.f;
            check(pcm[2*i]==dry[2*i]*(i>=257?.25f:1)*sign &&
                  pcm[2*i+1]==dry[2*i+1]*(i>=1001?.5f:1)*sign,"automation offset");
            if(i<17||i>=4900)check(!pcm[2*i] && !pcm[2*i+1],"gate or panic");
            changed|=pcm[2*i]!=pcm[2*i+1];
        }
        check(changed && pcm[36]!=0,"missing note/effect");
        // Consume each list in its creating expression. In particular, do not
        // keep views of temporary backing arrays in a range-for aggregate.
        auto partition=[&](std::initializer_list<uint32_t> pattern){
            x.restart();check(render(x,5120,pattern)==pcm,"partition-dependent audio");
        };
        partition({1});partition({64});partition({128});partition({3,127,254,5,16});
    }
    Instance synth(reed,48000),fx(trim,48000);
    Instance wrong(trim,44100);reject([&]{Chain c(synth,wrong);});
    Notes tone;tone.midi(0,0x90,69,110);tone.glide(24000,0,1,81,12000);
    tone.events.push_back(automate(0,1002,0));
    Chain x(synth,fx,std::move(tone.events));auto pcm=render(x,48000);
    auto hz=[&](int from,int to){
        int n=0;for(int f=from;f<to;f++)n+=pcm[f*2]<=0 && pcm[f*2+2]>0;
        return n*48000./(to-from);
    };
    check(std::abs(hz(2400,21600)-440)<=2.5 && std::abs(hz(36000,47999)-880)<5,"glide pitch");
    // A stolen note's stale Off/Glide must not alter the replacement voice.
    auto stolen=[](bool stale){
        Notes n;auto id=n.midi(0,0x90,52,80);
        for(int j=0;j<8;j++)n.midi(5,0x90,uint8_t(54+j),60);
        if(stale){n.glide(25,0,id,92,266);n.midi(26,0x80,52,0);}
        return std::move(n.events);
    };
    Chain first(synth,fx,stolen(true)),second(synth,fx,stolen(false));
    first.restart();auto one=render(first,1000);second.restart();check(one==render(second,1000),"stale gesture");
    std::cout<<"A4 "<<hz(2400,21600)<<" Hz -> "<<hz(36000,47999)<<" Hz. MIDI FIFO, stolen voices, sample automation, 5 rates x 5 block patterns OK\n";
}
}
int main(int argc,char** argv){return run(argc,argv,exercise);}
