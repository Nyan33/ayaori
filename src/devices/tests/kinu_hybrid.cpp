// SPDX-License-Identifier: GPL-3.0-only
#include "../kinu.hpp"
#include "../codec.hpp"
#include <fstream>
#include <chrono>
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

#define REQUIRE(c) do{if(!(c))throw std::runtime_error(std::string(#c)+" at "+std::to_string(__LINE__));}while(false)

namespace {
SamplePtr testWave(int rate=48000,int channelCount=1,double hz=220.){
    auto s=std::make_shared<Sample>();s->rate=rate;s->channels=channelCount;
    for(int i=0;i<rate*2;++i){
        auto x=std::sin((i*std::numbers::pi*2.)*hz/rate);
        s->pcm.push_back(int16_t(x*24000));
        if(channelCount==2)s->pcm.push_back(int16_t(x*12000));
    }
    return s;
}
Song voice(int key=57){
    Song s;
    auto& inst=s.rack.instruments[1];
    inst.enabled=true;inst.kinu=KinuPresets.back().patch;
    s.tracks[1].clips[0].notes.push_back({s.nextId++,0,3*PPQ,key,112});
    return s;
}
KinuPatch& tone(Song& s){return *s.rack.instruments[1].kinu;}
using Pcm=std::vector<float>;
Pcm renderVoice(const Song& s,int rate=48000,int count=48000,int quantum=137,int first=0){
    REQUIRE(s.valid());
    Stream stream(s,rate);Pcm result(count*2,0.f);
    for(int k=0;k<count;k+=quantum)stream.render(k+first,std::min(quantum,count-k),result.data()+2*k);
    for(auto x:result)REQUIRE(std::isfinite(x));
    return result;
}
double rms(const Pcm& v,int ch=0,int start=0,int length=-1){
    if(length<0)length=int(v.size()/2)-start;
    double sum=0;
    for(int i=start;i<start+length;++i)sum+=v[2*i+ch]*v[2*i+ch];
    return std::sqrt(sum/length);
}
double pitch(const Pcm& v,int rate,int start,int length){
    int count=0;
    for(int i=start;i<start+length-1;++i)if(v[i*2]<0&&v[2*i+2]>=0)++count;
    return double(count)*rate/length;
}

void modes(){
    auto s=voice();auto& p=tone(s);auto bare=renderVoice(s);
    for(int osc:{0,1}){
        p.blend=osc*100;
        auto& src=p.osc[osc];
        src.sample=true;REQUIRE(!s.valid());
        src.load(testWave(48000,1,345),57);
        auto loaded=renderVoice(s);
        REQUIRE(std::abs(pitch(loaded,48000,3700,24000)-345)<3);
        REQUIRE(renderVoice(s,48000,48000,512)==loaded);
        src.sample=false;
        auto tab=renderVoice(s);
        REQUIRE(loaded!=tab);
        REQUIRE(std::abs(pitch(tab,48000,3700,24000)-220)<3);
        src.sample=true;REQUIRE(renderVoice(s)==loaded);
        src={};
    }
    p.blend=0;REQUIRE(renderVoice(s)==bare);
    p.osc[0].load(testWave(44100,1,131.),57);
    auto a=renderVoice(s);
    p.blend=100;
    p.osc[1].load(testWave(32000,1,462.),57);
    auto b=renderVoice(s);
    p.blend=40;auto both=renderVoice(s);
    for(size_t i=0;i<both.size();++i)REQUIRE(std::abs(both[i]-(.60*a[i]+.40*b[i]))<1.e-6);
    std::cout<<"A and B retain their own files in table mode. Independent 44.1/32 kHz sources, 60:40 sum verified.\n";
}
void balance(){
    auto s=voice();auto& p=tone(s);
    for(int osc:{0,1})for(bool sample:{false,true}){
        p.blend=osc*100;
        auto& src=p.osc[osc];
        if(sample)src.load(testWave(48000,2),57);
        auto original=renderVoice(s);const auto level=rms(original);
        REQUIRE(level>.01);
        src.gain=50;src.pan=-100;
        auto left=renderVoice(s);REQUIRE(std::abs(rms(left)/level-.5)<1.e-5&&rms(left,1)==0.);
        src.pan=100;auto right=renderVoice(s);
        REQUIRE(rms(right)==0.&&std::abs(rms(right,1)/rms(original,1)-.5)<1.e-5);
        src.gain=0;auto off=renderVoice(s);REQUIRE(rms(off)==0.&&rms(off,1)==0.);
        src.gain=101;REQUIRE(!s.valid());src={};
    }
    p.blend=0;p.tuneA=12;p.fineA=100;
    REQUIRE(std::abs(pitch(renderVoice(s),48000,5000,24000)-466.16)<3);
    std::cout<<"A/B gain, hard pan, mute and cent tuning verified on real samples and tables.\n";
}

void tracking(){
    for(int rate:{44100,48000,96000}){
        auto s=voice(69);auto& p=tone(s);auto& a=p.osc[0];
        a.load(testWave(32000,1,147.),57);
        auto pitchOf=[&]{return pitch(renderVoice(s,rate,rate*2/3),rate,rate/12,rate/2);};
        REQUIRE(std::abs(pitchOf()-294)<3.);
        a.tracking=false;REQUIRE(std::abs(pitchOf()-147)<3.);
        p.tuneA=12;REQUIRE(std::abs(pitchOf()-294)<3.);
        p.fineA=-100;REQUIRE(std::abs(pitchOf()-277.5)<3.);
        a.tracking=true;a.root=81;REQUIRE(std::abs(pitchOf()-138.75)<3.);
        a.root=128;REQUIRE(!s.valid());a.root=-1;REQUIRE(!s.valid());
    }
    std::cout<<"32 kHz source at 44.1/48/96 kHz: key tracking, fixed rate, root, transpose and fine verified.\n";
}
void glides(){
    for(int rate:{44100,48000}){
        auto s=voice();auto& a=tone(s).osc[0];
        a.load(testWave(),57);
        auto& n=s.tracks[1].clips[0].notes.front();
        n.slides.push_back({Step,Step,69,100,0,82});
        auto bent=renderVoice(s,rate,rate,109);
        REQUIRE(std::abs(pitch(bent,rate,rate/3,rate/2)-466.16)<3.);
        auto seek=renderVoice(s,rate,rate/2,179,rate/5);
        REQUIRE(std::equal(seek.begin(),seek.end(),bent.begin()+2*(rate/5)));
        a.tracking=false;
        auto fixed=renderVoice(s,rate,rate,1024);
        REQUIRE(std::abs(pitch(fixed,rate,rate/3,rate/2)-220)<3.);
        REQUIRE(rms(fixed,0,rate/3,rate/2)<rms(fixed,0,rate/30,rate/16)*.85);
        a.tracking=true;
        auto both=s;
        both.tracks[1].clips[0].notes.push_back({both.nextId++,0,3*PPQ,56,71});
        auto neighbor=both;
        neighbor.tracks[1].clips[0].notes.erase(neighbor.tracks[1].clips[0].notes.begin());
        auto sum=renderVoice(both,rate,rate),other=renderVoice(neighbor,rate,rate);
        for(size_t i=0;i<sum.size();++i)REQUIRE(std::abs(sum[i]-bent[i]-other[i])<2.e-6);
    }
    std::cout<<"A3 -> A4 + 100 cents at 44.1/48 kHz: block and seek identity; chord neighbour isolated.\n";
}
void trims(){
    auto s=voice();auto& a=tone(s).osc[0];
    auto isolated=std::make_shared<Sample>(*testWave());
    for(int i=0;i<isolated->frames();++i)
        isolated->pcm[i]=(i>=2400&&i<11820)?0:21000;
    a.load(isolated,57);a.first=a.loopIn=2400;a.last=a.loopOut=11820;
    REQUIRE(rms(renderVoice(s))==0.);
    a.first=a.loopIn=100;auto lead=renderVoice(s);REQUIRE(rms(lead,0,250,1000)>.02);
    REQUIRE(rms(lead,0,2400)==0.);
    a.first=a.loopIn=2400;
    for(int rate:{44100,48000,96000}){
        auto silent=renderVoice(s,rate,rate/3);
        REQUIRE(rms(silent)==0.);
        a.last=a.loopOut=14820;
        auto tail=renderVoice(s,rate,rate/3);
        REQUIRE(rms(tail,0,rate/5,rate/20)>.02);
        REQUIRE(rms(tail,0,rate*27/100)==0.);
        a.last=a.loopOut=11820;
    }
    a.loopOut=11821;REQUIRE(!s.valid());a.loopOut=11820;
    a.first=-1;REQUIRE(!s.valid());
    std::cout<<"Exclusive trim edges do not bleed outside PCM, including fractional reads on both sides.\n";
}
void looped(){
    auto s=voice();auto& a=tone(s).osc[0];
    auto ramp=std::make_shared<Sample>(*testWave());
    for(int i=0;i<ramp->frames();++i)
        ramp->pcm[i]=int16_t(i<2000?19000:i<4000?-20000+20*(i-2000):0);
    a.load(ramp,57);a.loopIn=2000;a.loopOut=4000;a.loop=true;
    auto hard=renderVoice(s);
    REQUIRE(hard[2000]>0 && hard[4000]<0);
    REQUIRE(std::abs(hard[2*4000]-hard[2*3999])>.05);
    a.fadeMs=6;auto soft=renderVoice(s);
    REQUIRE(std::abs(soft[2*4000]-soft[2*3999])<.003);
    REQUIRE(rms(soft,0,42000)>.015);
    REQUIRE(renderVoice(s,48000,48000,197)==soft);
    auto seek=renderVoice(s,48000,2048,113,32002);
    REQUIRE(std::equal(seek.begin(),seek.end(),soft.begin()+64004));
    a.loopIn=2100;a.loopOut=2101;a.fadeMs=250;
    auto minimal=renderVoice(s);REQUIRE(rms(minimal,0,42000)>.015);
    a.loop=false;REQUIRE(rms(renderVoice(s),0,42000)==0.);
    a.loopIn=a.loopOut;REQUIRE(!s.valid());
    std::cout<<"First transient, exact loop, overlap, single-frame loop, late seek and loop-off verified.\n";
}

template<class F> bool throws(F work){
    try{work();return false;}catch(const std::exception&){return true;}
}
void formats(){
    auto s=voice();int schema=0;
    // Generated by d062941's unmodified v7 writer, not this build.
    const auto previous=readSong("kinu-v7.ayaori",&schema);
    REQUIRE(previous==s&&schema==7&&renderVoice(previous)==renderVoice(s));
    auto legacy=encode(previous);
    REQUIRE(decode(legacy,&schema)==s&&schema==7);
    REQUIRE(encode(decode(legacy))==legacy);
    auto& p=tone(s);p.fineA=-14;
    p.osc[0].load(testWave(48000,2),58);
    p.osc[0].first=21;p.osc[0].loopIn=103;p.osc[0].loopOut=54385;
    p.osc[0].fadeMs=8;p.osc[0].loop=true;p.osc[0].gain=60;
    p.osc[1].load(testWave(22050,1,333.),61);p.osc[1].sample=false;
    p.osc[1].tracking=false;p.osc[1].pan=27;
    auto encoded=encode(s);
    auto restored=decode(encoded,&schema);
    REQUIRE(schema==8&&restored==s&&encode(restored)==encoded);
    REQUIRE(tone(restored).osc[0].audio!=p.osc[0].audio&&renderVoice(s)==renderVoice(restored));
    auto patch=encodePatch(s.rack.instruments[1]);
    REQUIRE(decodePatch(patch)==s.rack.instruments[1]);
    auto damaged=patch;
    auto first=damaged.find("[48000,2,\"");REQUIRE(first!=std::string::npos);
    damaged[first+10]='?';REQUIRE(throws([&]{decodePatch(damaged);}));
    REQUIRE(throws([&]{decodePatch(patch+"[]");}));
    REQUIRE(throws([&]{decodePatch(patch.substr(0,patch.size()-2));}));
    REQUIRE(throws([&]{decodePatch("{\"kinu\":1,\"path\":\"../some-file\"}");}));
    REQUIRE(throws([&]{decodePatch(std::string(MaxPatchBytes+1,' '));}));
    encoded.replace(encoded.find("\"schema\":8"),10,"\"schema\":7");
    REQUIRE(throws([&]{decode(encoded);}));
    std::cout<<"Self-contained stereo/mono A+B, dormant layer and region settings: v8 roundtrip; v7 writer unchanged.\n";
}
void portable(){
    namespace fs=std::filesystem;
    const auto home=fs::temp_directory_path()/("kinu-portable-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(fs::create_directory(home));
    auto wav=home/"original.wav", song=home/"track.ayaori", file=home/"sound.kinu";
    auto plan=compile(voice());plan.frames=Rate/3;
    writeWav(plan,wav);
    auto s=voice();auto& p=tone(s);
    p.osc[0].load(readWav(wav),57);
    p.osc[0].loop=true;p.osc[0].fadeMs=9;
    p.osc[1].load(testWave(32000,2,110.),57);p.blend=40;
    p.osc[1].gain=73;p.osc[0].pan=-28;p.osc[1].pan=42;
    auto reference=renderVoice(s);REQUIRE(rms(reference)>.01);
    saveSong(s,song);
    {
        std::ofstream out(file,std::ios::binary);
        auto data=encodePatch(s.rack.instruments[1]);REQUIRE(data.find("original.wav")==data.npos);
        out<<data;out.close();REQUIRE(out.good());
    }
    REQUIRE(fs::remove(wav)&&!fs::exists(wav));
    s=Song{};
    auto opened=readSong(song);
    REQUIRE(renderVoice(opened)==reference);REQUIRE(fs::remove(song));
    std::ifstream in(file,std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)),{});in.close();
    auto second=voice();second.rack.instruments[1]=decodePatch(bytes);
    REQUIRE(renderVoice(second)==reference);
    REQUIRE(fs::remove(file)&&fs::remove(home));
    std::cout<<"Source WAV removed before project reload; both WAV and project removed before patch reload. Stereo PCM identical.\n";
}

void matrix(){
    using R=KinuRoute;
    auto s=voice();auto& p=tone(s);p.morphA=60;p.cutoff=5400;p.edge=14;
    p.osc[0].gain=42;p.macro[0]=71;p.macro[1]=80;
    const auto dry=renderVoice(s);
    for(int from:{R::Macro1,R::Macro2,R::Lfo,R::Envelope,R::Velocity,R::Key}){
        p.routes[0]={from,R::PanA,64,true};
        auto wet=renderVoice(s);
        REQUIRE(wet!=dry);
        p.routes[0].enabled=false;
        REQUIRE(renderVoice(s)==dry);
    }
    p.routes[0]={R::Lfo,R::Cutoff,80,true};
    auto sweeping=renderVoice(s);REQUIRE(sweeping!=dry);
    REQUIRE(renderVoice(s,48000,48000,211)==sweeping);
    p.routes[1]={R::Macro1,R::GainA,42,true};p.routes[2]={R::Macro1,R::PanA,-79,true};
    auto both=renderVoice(s);REQUIRE(both!=sweeping&&rms(both)>rms(sweeping)&&rms(both,1)<rms(both));
    p.routes[3]={R::Macro1,R::Blend,-38,true};
    auto encoded=encode(s);auto round=decode(encoded);REQUIRE(s==round&&renderVoice(round)==both);
    auto patch=encodePatch(s.rack.instruments[1]);REQUIRE(decodePatch(patch)==s.rack.instruments[1]);
    p.routes[0].to=R::StartA;REQUIRE(!s.valid());
    p.routes[0]={R::Key,-5,100,true};REQUIRE(!s.valid());
    p.routes[0]={R::Macro4,R::GainB,101,false};REQUIRE(!s.valid());
    p.routes[0]={};p.macro[0]=-1;REQUIRE(!s.valid());
    std::cout<<"Signed routes, all six source kinds, parallel destinations, bypass and modulation after recall verified.\n";
}
void macros(){
    using R=KinuRoute;
    auto s=voice();
    auto& notes=s.tracks[1].clips[0].notes;
    notes.front().length=PPQ;notes.push_back({s.nextId++,PPQ*2,PPQ,57,112});
    auto& p=tone(s);auto split=std::make_shared<Sample>(*testWave());auto head=testWave(48000,1,440.);
    std::copy(head->pcm.begin(),head->pcm.begin()+Rate,split->pcm.begin()+Rate);
    p.osc[0].load(split,57);p.routes[0]={R::Macro1,R::StartA,50,true};
    auto one=renderVoice(s,Rate,Rate*2);
    p.macro[0]=100;auto two=renderVoice(s,Rate,Rate*2);
    REQUIRE(std::abs(pitch(one,Rate,3000,16000)-220)<4);
    REQUIRE(std::abs(pitch(two,Rate,3000,16000)-440)<4);
    p.macro[0]=0;
    REQUIRE(s.create({Param::Macro1,2}));
    s.automation.back().keys={{0,0,true},{Step,100,true},{SongTicks,100,true}};
    auto mixed=renderVoice(s,Rate,Rate*2);
    REQUIRE(std::equal(mixed.begin(),mixed.begin()+2*Rate,one.begin()));
    REQUIRE(std::equal(mixed.begin()+2*Rate,mixed.end(),two.begin()+2*Rate));
    auto seek=renderVoice(s,Rate,3000,217,Rate+4123);
    REQUIRE(std::equal(seek.begin(),seek.end(),mixed.begin()+2*(Rate+4123)));
    int version=0;auto loaded=decode(encode(s),&version);
    REQUIRE(version==8&&renderVoice(loaded,Rate,Rate*2,512)==mixed);
    p.routes[1]={R::Macro1,R::PanA,90,true};auto pan=renderVoice(s,Rate,Rate*2);
    REQUIRE(rms(pan,0,8400,12000)<rms(pan,1,8400,12000)*.11);
    REQUIRE(std::equal(pan.begin(),pan.begin()+Rate/4,mixed.begin()));
    auto full=voice();REQUIRE(full.create(Tempo));
    for(int owner=1;owner<=3;++owner){
        full.rack.instruments[owner-1].kinu=KinuPresets.back().patch;
        REQUIRE(full.create({Param::Gain,owner}));REQUIRE(full.create({Param::Mute,owner}));
        for(auto id:KinuParams)REQUIRE(full.create({id,owner}));
    }
    REQUIRE(full.automation.size()==MaxAutomation&&full.valid());
    auto text=encode(full);REQUIRE(decode(text,&version)==full&&version==8);
    auto damaged=text;damaged.replace(damaged.find("\"schema\":8"),10,"\"schema\":7");
    REQUIRE(throws([&]{decode(damaged);}));
    std::cout<<"Macro 1 moved oscillator A to the 440 Hz region of a 220+440 Hz WAV. A change mid-note kept 220 Hz, affected pan immediately, and latched 440 Hz on the next key. 31 lanes saved.\n";
}


using F=KinuInsert;
void chain(){
    auto s=voice();auto& fx=tone(s).fx;
    auto outside=s.rack.bus;
    const int first=fx.append(F::Delay),next=fx.append(F::Delay),active=fx.append(F::Drive);
    REQUIRE(first&&next&&active&&first!=next&&fx.valid());
    fx.slotsByOrder[0].params[0]=108;fx.slotsByOrder[1].params[0]=307;
    REQUIRE(fx.move(active,0)&&fx.index(first)==1&&fx.index(next)==2);
    REQUIRE(fx.slotsByOrder[1].params[0]==108&&fx.slotsByOrder[2].params[0]==307);
    REQUIRE(fx.remove(first)&&fx.index(first)<0&&fx.index(next)==1&&fx.slotsByOrder[1].params[0]==307);
    REQUIRE(!fx.move(next,9)&&!fx.remove(first)&&!fx.append(0));
    while(fx.count<KinuFx::capacity)REQUIRE(fx.append(F::Chorus)>first);
    REQUIRE(!fx.append(F::Comp)&&s.valid()&&outside==s.rack.bus);
    REQUIRE(decode(encode(s))==s);auto inst=s.rack.instruments[1];
    REQUIRE(decodePatch(encodePatch(inst))==inst);
    auto previous=fx;
    fx.slotsByOrder[1].id=fx.slotsByOrder[0].id;REQUIRE(!s.valid());fx=previous;
    fx.slotsByOrder[0].type=7;REQUIRE(!s.valid());fx=previous;
    fx.slotsByOrder[0].mix=101;REQUIRE(!s.valid());fx=previous;
    fx.slotsByOrder[1].params[1]=99;REQUIRE(!s.valid());fx=previous;
    fx.count=9;REQUIRE(!s.valid());
    std::cout<<"Instrument inserts: stable IDs, two distinct Delays, order, removal, bounded size, invalid rows and patch recall passed. F9 intact.\n";
}
void toneFx(){
    auto s=voice();auto& p=tone(s);
    for(int rate:{8000,44100,48000,96000,192000}){
        auto dry=renderVoice(s,rate,rate/2);
        REQUIRE(p.fx.append(F::Drive));auto sat=renderVoice(s,rate,rate/2);REQUIRE(sat!=dry);
        auto& fx=p.fx.slotsByOrder[0];fx.params[0]=273;fx.params[2]=2500;
        auto pushed=renderVoice(s,rate,rate/2);REQUIRE(pushed!=sat);
        REQUIRE(pushed==renderVoice(s,rate,rate/2,179));
        p.fx={};REQUIRE(p.fx.append(F::Chorus));auto wet=renderVoice(s,rate,rate/2);
        REQUIRE(wet!=dry);
        bool spread=false;
        for(int i=rate/20;i<rate/3;++i)spread|=std::abs(wet[i*2]-wet[i*2+1])>1.e-4;
        REQUIRE(spread);
        auto& chorus=p.fx.slotsByOrder[0];chorus.params[2]=0;
        auto center=renderVoice(s,rate,rate/2);
        for(int i=0;i<rate/2;++i)REQUIRE(center[i*2]==center[i*2+1]);
        p.fx={};
    }
    std::cout<<"Drive, tone and modulated stereo chorus across 8..192 kHz; width zero collapses equal inputs to identical channels.\n";
}
void rackFx(){
    auto s=voice();auto& p=tone(s);
    for(int type:{F::Eq,F::Delay,F::Room,F::Comp}){
        auto dry=renderVoice(s);
        REQUIRE(p.fx.append(type));auto& insert=p.fx.slotsByOrder.front();
        auto wet=renderVoice(s);REQUIRE(wet!=dry&&rms(wet)>.001);
        if(type==F::Delay||type==F::Room){
            auto tail=s;tail.tracks[1].clips[0].notes.front().length=Step;
            auto delayed=renderVoice(tail);
            REQUIRE(rms(delayed,0,Rate/3,Rate/4)>.00001);
        }
        if(type==F::Comp)REQUIRE(rms(wet)<rms(dry));
        for(int i=0;i<4;++i){
            auto value=insert.params[i];
            auto& desc=insert.spec().knobs[i];
            // Feedback becomes audible on the second echo. Include release
            // tails here, not just the first half-second of the held note.
            insert.params[i]=desc.minimum;auto low=renderVoice(s,Rate,Rate*2);
            insert.params[i]=desc.maximum;auto high=renderVoice(s,Rate,Rate*2);
            // Width only changes stereo input. Its action is tested below.
            if(i!=3||(type!=F::Delay&&type!=F::Room)){
                if(low==high)std::cerr<<insert.spec().name<<" / "<<desc.name<<": unchanged\n";
                REQUIRE(low!=high);
            }
            insert.params[i]=value;
        }
        REQUIRE(renderVoice(decode(encode(s)))==wet);
        p.fx={};
    }
    p.osc[0].load(testWave(Rate,2),57);
    for(int type:{F::Delay,F::Room}){
        REQUIRE(p.fx.append(type));auto& insert=p.fx.slotsByOrder.front();
        insert.params[3]=0;auto mono=renderVoice(s);insert.params[3]=170;
        REQUIRE(renderVoice(s)!=mono);p.fx={};
    }
    std::cout<<"Three-band EQ, filtered delay, reverb tail and compression all change audio. All four settings of each tested.\n";
}
void orderFx(){
    auto s=voice();auto& p=tone(s);
    auto dry=renderVoice(s);
    for(int type:{F::Drive,F::Chorus,F::Eq,F::Delay,F::Room,F::Comp}){
        p.fx.append(type);auto& insert=p.fx.slotsByOrder.front();
        insert.mix=100;auto wet=renderVoice(s);REQUIRE(dry!=wet);
        insert.mix=30;auto blend=renderVoice(s);
        for(size_t i=0;i<dry.size();++i)REQUIRE(std::abs(blend[i]-std::lerp(dry[i],wet[i],.30f))<.000001);
        insert.mix=0;REQUIRE(renderVoice(s)==dry);insert.mix=85;insert.enabled=false;
        REQUIRE(renderVoice(s)==dry);p.fx={};
    }
    const auto drive=p.fx.append(F::Drive);p.fx.append(F::Chorus);
    p.fx.append(F::Comp);p.fx.append(F::Eq);p.fx.append(F::Delay);p.fx.append(F::Room);
    auto ordered=renderVoice(s);
    REQUIRE(p.fx.move(drive,5));auto moved=renderVoice(s);REQUIRE(ordered!=moved);
    REQUIRE(renderVoice(decode(encode(s)),Rate,Rate,311)==moved);
    auto copy=voice();copy.rack.instruments[1]=decodePatch(encodePatch(s.rack.instruments[1]));
    REQUIRE(renderVoice(copy)==moved);
    Stream first(s),second(s);
    Pcm after(Rate*2);constexpr int transition=16253;
    first.render(0,transition,after.data());
    int head=second.continueFrom(first,transition);REQUIRE(head==transition);
    second.render(head,Rate-head,after.data()+2*head);
    REQUIRE(moved==after);
    auto rack=s.rack.bus;s.rack.bus[1].append(Fx::Delay);
    auto outside=s.rack.bus;REQUIRE(outside!=rack&&renderVoice(s)!=moved);
    p.fx={};REQUIRE(s.rack.bus==outside&&renderVoice(s)!=dry);
    std::cout<<"0/30/100 percent, bypass on all six, serial order, live tail transfer, standalone patch recall and independent track FX passed.\n";
}

}
int main(int argc,char** argv){
    try{
        std::string_view test=argc==2?argv[1]:"";
        if(test=="modes")modes();
        else if(test=="balance")balance();
        else if(test=="tracking")tracking();
        else if(test=="glides")glides();
        else if(test=="trims")trims();
        else if(test=="looped")looped();
        else if(test=="formats")formats();
        else if(test=="portable")portable();
        else if(test=="matrix")matrix();
        else if(test=="macros")macros();
        else if(test=="chain")chain();
        else if(test=="toneFx")toneFx();
        else if(test=="rackFx")rackFx();
        else if(test=="orderFx")orderFx();
        else return 2;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
