// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../native_fields.hpp"
#include "../transport.hpp"
#include "check.hpp"
#include "watch_heap.hpp"
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
using Audio=std::vector<float>;
Song dry(){
    auto s=Song::blank(120);
    s.minimumTicks=0;
    CHECK(s.activate(0));
    auto& track=s.tracks[0];
    track.generator=2;
    track.placements[0]={PPQ,PPQ};
    track.clips[0].notes.push_back({s.nextId++,0,PPQ,62,100});
    return s;
}
Audio capture(const Song& s,int block=113){
    CHECK(s.valid());
    Stream stream(s,Rate);
    Audio result(2*stream.plan.frames);
    watching=true;
    for(int i=0;i<stream.plan.frames;i+=block)
        stream.render(i,std::min(block,stream.plan.frames-i),result.data()+i*2);
    watching=false;
    CHECK(!allocations && !frees);
    for(const auto sample:result)CHECK(std::isfinite(sample));
    return result;
}
void ramp(Song& s,ControlKey key,double start,double finish,bool hold=false){
    const auto info=s.control(key);
    CHECK(info && s.placeControl(key,*info,0,PPQ));
    s.automation.back().keys={{0,info->encode(start),hold},{PPQ/2,info->encode(finish),hold},{PPQ,info->encode(finish),hold}};
}
void continuation(){
    const auto key=stripKey(Master,Native::Pan);
    for(const int start:{Step,2*Step}){
        auto s=dry();
        const auto info=*s.control(key);
        CHECK(s.placeControl(key,info,0,Step));
        s.automation.back().keys.back().value=info.encode(50.);
        const auto reference=capture(s);
        CHECK(s.placeControl(key,info,start,start+Step));
        CHECK(s.automation.back().keys.front().value==info.encode(50.));
        CHECK(reference==capture(s));
        auto moved=info;moved.initial=-50;
        CHECK(s.placeControl(key,moved,start+Step,PPQ,-1,ControlSeed::Touched));
        CHECK(s.automation.back().keys.front().value==info.encode(-50.));
        CHECK(reference!=capture(s));
    }
}
void pan(){
    const auto plain=capture(dry());
    CHECK(plain.size()==Rate);
    for(int channel:{0,FirstBus,Master}){
        auto s=dry();
        if(channel==FirstBus){
            s.rack.routing.groups.front().name="Pre-Master";
            CHECK(s.rack.routing.connect(0,channel,true));
        }
        ramp(s,stripKey(channel,Native::Pan),-100,100);
        const auto swept=capture(s);
        CHECK(swept!=plain && capture(s,1)==swept && capture(s,503)==swept);
        for(int i=0;i<Rate/2;++i){
            const auto part=std::clamp(4.*i/Rate,0.,1.);
            CHECK(std::abs(swept[i*2]-plain[i*2]*std::min(1.,2.*(1.-part)))<1.e-6);
            CHECK(std::abs(swept[i*2+1]-plain[i*2+1]*std::min(1.,2.*part))<1.e-6);
        }
    }
}
void stacking(){
    auto s=dry();
    auto& bus=s.rack.bus[Master];
    const int first=bus.append(Utility{true,false,10});
    const int next=bus.append(Utility{true,false,-110});
    const auto mixed=capture(s);
    const auto key=insertKey(Master,*bus.find(next),Native::Bypass);
    ramp(s,key,0,1,true);
    const auto result=capture(s);
    CHECK(result!=mixed && capture(s,256)==result);
    auto solo=dry();
    CHECK(solo.rack.bus[Master].append(Utility{true,false,10}));
    const auto remaining=capture(solo);
    for(int i=0;i<Rate;++i)CHECK(result[i]==(i<Rate/2?mixed[i]:remaining[i]));
    CHECK(bus.move(next,0));
    CHECK(s.automation.front().target.key==key && bus.find(first));
    const auto swapped=capture(s);
    for(int i=0;i<Rate;++i)CHECK(std::abs(swapped[i]-result[i])<1.e-6);
    s.automation.clear();
    ramp(s,insertKey(Master,*bus.find(next),Native::Trim),-6,9);
    CHECK(capture(s)!=swapped && capture(s,53)==capture(s,401));
}
void echo(){
    auto s=dry();
    auto& bus=s.rack.bus[0];
    const auto id=bus.append(Delay{true,false,false,83,720,0,100,47});
    const auto wet=capture(s);
    const auto plain=capture(dry());
    CHECK(wet!=plain);
    ramp(s,insertKey(0,*bus.find(id),Native::Mix),0,100,true);
    const auto result=capture(s);
    CHECK(capture(s,53)==result);
    for(int i=0;i<Rate;++i)CHECK(result[i]==(i<Rate/2?plain[i]:wet[i]));
    ramp(s,insertKey(0,*bus.find(id),Native::Feedback),80,4);
    ramp(s,insertKey(0,*bus.find(id),Native::Time),25,145);
    CHECK(capture(s,53)!=result && capture(s,53)==capture(s,408));
}
void delayIdentity(){
    // Two copies of the *same* processor, intentionally distinguishable
    // by time, wet level and feedback. A lane bound to a list position
    // would apply the change to the wrong unit after moving the second.
    auto s=dry();
    auto& bus=s.rack.bus[0];
    const int first=bus.append(Delay{true,false,false,39,720,89,44,19});
    const int second=bus.append(Delay{true,false,true,127,720,57,79,22});
    bus.find(first)->mix=81;
    bus.find(second)->mix=27;
    const auto key=insertKey(0,*bus.find(second),Native::Mix);
    auto info=*s.control(key);
    info.initial=45;
    CHECK(s.placeControl(key,info,0,PPQ,0,ControlSeed::Touched));
    CHECK(s.automation.size()==1 && s.automation.front().target.key==key);
    const auto verify=[&]{
        int schema=0;
        auto reloaded=decode(encode(s),&schema);
        CHECK(schema==17 && reloaded==s);
        const auto automated=capture(reloaded,53);
        CHECK(automated==capture(s,211));
        reloaded.automation.clear();
        auto& fx=reloaded.rack.bus[0];
        CHECK(fx.find(first)->mix==81 && fx.find(second)->mix==27);
        fx.find(second)->mix=45;
        CHECK(capture(reloaded,53)==automated);
        fx.find(second)->mix=27;
        fx.find(first)->mix=45;
        CHECK(capture(reloaded,53)!=automated);
    };
    verify();
    CHECK(bus.move(second,0) && bus.entries[0].id==second);
    verify();
    std::cout<<"Two distinct delays: captured #2 equals only the #2 reference before/after reordering and reopening.\n";
}
void downstream(){
    auto s=dry();
    s.rack.routing.groups.front().name="Pre-Master";
    CHECK(s.rack.routing.connect(0,FirstBus,true));
    Neptunia voice;
    voice.enabled=true;
    CHECK(s.rack.bus[0].append(voice));
    const auto ref=capture(s);
    ramp(s,stripKey(FirstBus,Native::Mute),0,1,true);
    const auto result=capture(s);
    CHECK(ref!=result && capture(s,331)==result);
    for(int i=0;i<Rate;++i)CHECK(result[i]==(i<Rate/2?ref[i]:0.f));
}
}

int main(){
    continuation();
    pan();
    stacking();
    echo();
    delayIdentity();
    downstream();
    std::cout<<"Native slot, strip and submix automation render on the audible timeline\n";
}
