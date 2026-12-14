// SPDX-License-Identifier: GPL-3.0-only
#include "../kinu.hpp"
#include "../player.hpp"
#include "../../../project.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>

using namespace ayaori;
using namespace ayaori::devices;
#define REQUIRE(c) do{if(!(c))throw std::runtime_error(#c);}while(false)

namespace {
template<class F> double power(F sample,int n=2048){
    double p=0;
    for(int i=0;i<n;++i){const double x=sample(i);p+=x*x;}
    return p/n;
}
Song noteSong(){
    Song s;
    auto& inst=s.rack.instruments[0];
    inst.enabled=true;inst.kinu=KinuPresets.back().patch;
    s.tracks[0].clips[0].notes.push_back({s.nextId++,0,2*PPQ,69,127});
    return s;
}
std::vector<float> make(const Song& song,int rate,int count,int block=1000000,int start=0){
    Stream stream(song,rate);
    std::vector<float> out(count*2);
    for(int i=0;i<count;i+=block)stream.render(start+i,std::min(block,count-i),out.data()+2*i);
    return out;
}
void voices(){
    for(int rate:{44100,48000,96000}){
        auto s=noteSong();
        auto& note=s.tracks[0].clips[0].notes.front();
        note.pan=-100;
        note.slides.push_back({Step,Step,81,100,100,64});
        REQUIRE(s.valid());
        auto mono=make(s,rate,rate*2);
        REQUIRE(make(s,rate,rate*2,197)==mono);
        auto seek=make(s,rate,777,113,rate/5);
        REQUIRE(std::equal(seek.begin(),seek.end(),mono.begin()+2*(rate/5)));
        const auto start=rate/20,after=rate/2,size=rate/16;
        auto at=[&](int i,int c){return double(mono[i*2+c]);};
        auto amplitude=[&](int t,int c){return std::sqrt(power([&](int i){return at(i+t,c);},size));};
        REQUIRE(amplitude(start,1)==0.&&amplitude(after,0)==0.);
        double ratio=amplitude(after,1)/amplitude(start,0);
        REQUIRE(ratio>.49&&ratio<.52);
        int ups=0;
        for(int i=after;i<after+rate/4;++i)if(at(i,1)<0&&at(i+1,1)>=0)++ups;
        REQUIRE(std::abs(ups*4-932.33)<5.);
        REQUIRE(amplitude(rate,1)>0.&&amplitude(rate+rate/8,1)==0.);
        auto harmony=s;
        harmony.tracks[0].clips[0].notes={{harmony.nextId++,0,2*PPQ,62,81}};
        auto neighbor=make(harmony,rate,rate*2);
        auto second=harmony.tracks[0].clips[0].notes[0];second.id=s.nextId++;
        s.tracks[0].clips[0].notes.push_back(second);
        auto both=make(s,rate,rate*2);
        for(size_t i=0;i<both.size();++i)REQUIRE(std::abs(both[i]-mono[i]-neighbor[i])<1.e-6);
    }
    Song dense;
    auto& patch=dense.rack.instruments[1];
    patch.enabled=true;patch.kinu=KinuPresets[3].patch;
    for(int tick=0;tick<8*Step;tick+=Step)
        for(int i=0;i<12;++i)dense.tracks[1].clips[0].notes.push_back({dense.nextId++,tick,Step,48+i,76});
    REQUIRE(dense.valid());
    REQUIRE(make(dense,48000,65000,79)==make(dense,48000,65000,512));
    dense.rack.instruments[1].kinu->tuneB=25;
    REQUIRE(!dense.valid());
    std::cout<<"Per-note pitch/fine/pan/volume, independent chord, irregular buffers, skip and 96 overlapping releases passed\\n";
}
void automation(){
    for(auto id:KinuTargets){
        Song dry;REQUIRE(!dry.create({id,1}));
        auto s=noteSong();s.tracks[0].clips[0].notes.front().length=4*PPQ;
        s.rack.instruments[0].kinu=KinuPresets[0].patch;
        REQUIRE(s.create(Tempo));s.automation[0].keys={{0,74,false},{PPQ*3,181,false},{SongTicks,151,false}};
        const auto initial=make(s,48000,72000,127);
        auto target=Target{id,1};int base=s.value(target,0);
        REQUIRE(s.create(target)&&!s.create(target)&&s.value(target,Step)==base);
        const auto* def=describe(target);
        auto& clip=s.automation.back();
        clip.keys={{0,base,true},{Step,def->min,false},{PPQ,def->max,true},{SongTicks,def->max,false}};
        REQUIRE(s.valid());
        auto plan=compile(s);
        const auto edited=make(s,48000,72000,93);
        const int boundary=plan.clock.frame(Step);
        REQUIRE(std::equal(edited.begin(),edited.begin()+boundary*2,initial.begin()));
        REQUIRE(std::abs(edited[2*boundary+2]-initial[2*boundary+2])>1.e-6);
        REQUIRE(edited==make(s,48000,72000,512));
        auto seek=make(s,48000,720,77,boundary+5);
        REQUIRE(std::equal(seek.begin(),seek.end(),edited.begin()+2*(boundary+5)));
        clip.keys.front().value=def->max+1;REQUIRE(!s.valid());
        clip.keys.front().value=base;s.rack.instruments[0]={};REQUIRE(!s.valid());
    }
    std::cout<<"All four automation targets: held boundaries, tempo ramp, seek and waveform changes passed\\n";
}
void format(){
    int schema=0;
    for(const auto& item:KinuPresets){
        auto s=noteSong();
        s.rack.instruments[0].kinu=item.patch;
        s.tracks[0].clips[0].notes[0].slides.push_back({Step,Step,-1,-50,20,110});
        s.rack.bus[0].append(Fx::Delay);
        s.rack.bus[Master].append(Fx::Limiter);
        s.rack.instruments[1].kinu=KinuPresets[3].patch;
        s.rack.instruments[2].kinu=KinuPresets[4].patch;
        s.tracks[1].balance=54;
        REQUIRE(s.create(Tempo));
        for(int t=1;t<=3;++t){
            REQUIRE(s.create({Param::Gain,t})&&s.create({Param::Mute,t}));
            for(auto id:KinuTargets)REQUIRE(s.create({id,t}));
        }
        REQUIRE(s.automation.size()==LegacyAutomation&&s.valid());
        auto data=encode(s);
        auto restored=decode(data,&schema);
        REQUIRE(schema==7&&restored==s&&encode(restored)==data);
        REQUIRE(make(s,44100,22050)==make(restored,44100,22050,67));
        auto bad=data;
        auto at=bad.find("\"kinu\":[[");REQUIRE(at!=std::string::npos);
        bad.insert(at+9,"9999");
        auto rejected=[](const auto& text){try{(void)decode(text);return false;}catch(const std::exception&){return true;}};
        REQUIRE(rejected(bad));
        bad=data;bad.replace(bad.find("\"schema\":7"),10,"\"schema\":5");
        REQUIRE(rejected(bad));
        REQUIRE(rejected(data.substr(0,at)));
    }
    Song old;REQUIRE(decode(encode(old),&schema)==old&&schema==2);
    old.master=65;REQUIRE(decode(encode(old),&schema)==old&&schema==3);
    old.rack.bus[0].append(Fx::Eq);REQUIRE(decode(encode(old),&schema)==old&&schema==5);
    old.master=100;REQUIRE(decode(encode(old),&schema)==old&&schema==6);
    std::cout<<"Schema 7: 7 patch roundtrips with 19 automations and FX; older writers preserved, corrupt rows refused\\n";
}
void oscillators(){
    auto p=KinuPresets.back().patch;
    KinuSignal voice;voice.prepare(p,48000);
    constexpr int n=2048;
    for(int pick=0;pick<=100;pick+=5){
        double dc=0;
        for(int i=0;i<n;++i){
            const auto v=voice.wave(i/double(n),pick);
            REQUIRE(std::abs(v)<=1.00001);
            dc+=v;
        }
        REQUIRE(std::abs(dc)<.0001);
        REQUIRE(voice.wave(0,pick)==voice.wave(1,pick));
    }
    REQUIRE(power([&](int i){return voice.wave(i/double(n),0)-std::sin(2*std::numbers::pi*i/n);})<1.e-12);
    for(int k=0;k<4;++k){
        auto at=[&](int i,double x){return voice.wave(i/double(n),25.*k+x);};
        REQUIRE(power([&](int i){return at(i,0)-at(i,25);})>.01);
        REQUIRE(power([&](int i){return at(i,12.5)-(at(i,0)+at(i,25))*.5;})<1.e-14);
    }
    p.tuneB=12;voice.prepare(p,48000);
    KinuFrame base(p);
    for(int i=0;i<n;++i){
        double phase=i/double(n);
        auto sample=[&](double b){base.blend=b;return voice.oscillators(phase,440.,base).left;};
        const auto a=sample(0),b=sample(100);
        REQUIRE(std::abs(a-std::sin(2*std::numbers::pi*phase))<1.e-6);
        REQUIRE(std::abs(b-std::sin(2*std::numbers::pi*(phase*2+.125)))<1.e-6);
        REQUIRE(std::abs(sample(25)-(.75*a+.25*b))<1.e-10);
    }
    // A bright 8 kHz note must lose its third harmonic before it can alias.
    base.blend=0;base.morphA=50;
    const auto reference=voice.oscillators(.25,8000.,base).left;
    const auto second=voice.oscillators(.125,8000.,base).left-reference*std::sqrt(.5);
    REQUIRE(reference>.1&&second>0.);
    REQUIRE(power([&](int i){
        const double phase=i/double(n);
        return voice.oscillators(phase,8000.,base).left-reference*std::sin(2*std::numbers::pi*phase)
               -second*std::sin(4*std::numbers::pi*phase);
    })<1.e-12);
    REQUIRE(voice.oscillators(.29,24000.,base).left==0.);
    std::cout<<"5 spectra, 21 zero-DC positions, phase wrap, independent octave, mix and Nyquist guard passed\n";
}
void modulation(){
    auto p=KinuPresets.back().patch;
    p.attack=10;p.decay=50;p.sustain=35;p.release=100;
    KinuSignal voice;voice.prepare(p,48000);
    REQUIRE(voice.envelope(0,4800)==0&&voice.envelope(480,4800)==1.);
    REQUIRE(std::abs(voice.envelope(2880,4800)-.35)<1.e-9);
    REQUIRE(std::abs(voice.envelope(4800,4800)-.35)<1.e-9);
    REQUIRE(voice.envelope(240,240)==.5&&voice.envelope(2640,240)==.125);
    REQUIRE(voice.envelope(5040,240)==0.);
    KinuFrame frame(p);frame.morphA=50;
    auto powerAt=[&](double hz){
        frame.cutoff=hz;
        return power([&](int i){return voice.oscillators(i/2048.,440.,frame).left;});
    };
    REQUIRE(powerAt(65)<.002*powerAt(15000));
    REQUIRE(powerAt(950)<.90*powerAt(15000));
    p.morphA=50;p.blend=45;p.morphB=90;
    frame=KinuFrame(p);
    KinuSignal reference;reference.prepare(p,48000);
    for(int amount:{0,1,2}){
        auto q=p;
        if(!amount)q.depth=90;
        if(amount==1)q.sweep=-36;
        if(amount==2)q.edge=100;
        voice.prepare(q,48000);
        REQUIRE(power([&](int i){
            double phase=i*440./48000;
            return voice.at(phase,440.,i,16000,frame).left-reference.at(phase,440.,i,16000,frame).left;
        },16000)>.00001);
    }
    for(auto preset:KinuPresets)for(int rate:{8000,44100,48000,96000,192000}){
        voice.prepare(preset.patch,rate);
        KinuFrame frame(preset.patch);
        for(int i=0;i<rate*4;i+=41){
            double hz=std::exp2(i/(rate*.4))*30.;
            auto v=voice.at(i*hz/rate,hz,i,rate,frame);
            REQUIRE(std::abs(v.left)<3.01&&std::abs(v.right)<3.01);
        }
    }
    std::cout<<"ADSR at early key-up, low-pass spectra, edge, LFO and envelope sweep: 7 patches at 5 rates passed\n";
}
}
int main(int argc,char** argv){
    try{
        const std::string_view mode=argc==2?argv[1]:"";
        if(mode=="automation")automation();
        else if(mode=="format")format();
        else if(mode=="voices")voices();
        else if(mode=="oscillators")oscillators();
        else if(mode=="modulation")modulation();
        else return 2;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
