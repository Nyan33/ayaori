// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../native_fields.hpp"
#include "check.hpp"
#include <iostream>
#include <limits>
#include "../../../control_codec.hpp"
#include <sstream>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
int bind(Song& s,ControlKey key,int start=0,int finish=PPQ){
    auto info=s.control(key);CHECK(info);
    const int id=s.placeControl(key,*info,start,finish);
    CHECK(id && s.valid());return id;
}
void roundTrip(const Song& s){
    int version=0;
    const auto text=encode(s);
    const auto result=decode(text,&version);
    CHECK(version==17 && result==s && encode(result)==text);
}
void mixedMigration(){
    int schema=0;
    auto s=readSong("ayplug-v16.ayaori",&schema);
    CHECK(schema==16 && !hasControlBindings(s));
    auto& track=s.tracks[2];
    const auto& ay=track.ay.binding;
    CHECK(ay && !track.clips[0].notes.empty());
    CHECK(s.rack.routing.groups.front().name=="Pre-Master" && s.rack.routing.masterPan==14);
    track.clips[0].notes.front().colorGroup=11;
    const auto key=ControlKey::make(2,DeviceKind::AyInstrument,731);
    const ControlInfo info{"Filter","Hz",ay->id+":"+ay->binarySha,20,20000,230.5};
    const int id=s.placeControl(key,info,Step,PPQ);
    CHECK(id && s.attached(*s.clipById(id)));
    bind(s,stripKey(Master,Native::Pan));
    bind(s,stripKey(FirstBus,Native::Pan));
    roundTrip(s);
    // Loading an unavailable instrument is purely declarative: keep the
    // envelope and its exact identity, never substitute another module.
    auto data=encode(s);
    CHECK(data.find("\"noteGroups\":")<data.find("\"automationBindings\":"));
    const auto digest=data.find(ay->binarySha);
    CHECK(digest!=data.npos);
    data[digest]='b';reject([&]{decode(data);});
}
void bindingSection(){
    int schema=0;
    History h;
    auto& song=h.song;
    song=readSong("routed-v16.ayaori",&schema);
    CHECK(schema==16 && !hasControlBindings(song));
    CHECK(encode(song).find("automationBindings")==std::string::npos);
    auto& notes=song.tracks[2].clips[0].notes;
    CHECK(notes.size()==2);
    notes.front().colorGroup=3;
    roundTrip(song);
    const auto onlyGroups=encode(song);
    CHECK(onlyGroups.find("automationBindings")==std::string::npos);
    const auto key=stripKey(FirstBus,Native::Pan);
    const auto one=bind(song,key);
    const auto two=bind(song,key,2*PPQ,3*PPQ);
    bind(song,stripKey(Master,Native::Pan));
    roundTrip(song);
    const auto text=encode(song);
    const auto groups=text.find("\"noteGroups\":");
    const auto table=text.find(",\"automationBindings\":");
    const auto records=text.find("[[",table);
    CHECK(groups<table && table<records && records!=text.npos);
    auto change=[&](size_t pos,size_t size,const std::string& value){
        auto bad=text;bad.replace(pos,size,value);reject([&]{decode(bad);});
    };
    const auto end=text.rfind("}}");
    CHECK(end!=text.npos && end>records);
    change(table,end-table,"");                   // missing descriptor table
    change(table,0,text.substr(table,end-table));  // duplicate table
    change(table+2,1,"u");                        // unknown section
    change(records+1,end-records-3,"");           // claims empty even though curves exist
    change(records+2,std::to_string(one).size(),std::to_string(two));
    const auto next=text.find("],[",records);
    CHECK(next<end);
    change(records+1,next+1-records,"");          // incomplete table
    change(next+3,std::to_string(two).size(),std::to_string(one));
    change(groups,end-groups,text.substr(table+1,end-table-1)+","+text.substr(groups,table-groups));
    auto unbound=onlyGroups;
    unbound.insert(unbound.rfind("}}"),",\"automationBindings\":{\"version\":1,\"clips\":[]}");
    reject([&]{decode(unbound);});
    const auto before=song;
    CHECK(song.rack.removeBus(FirstBus) && h.commit(before));
    CHECK(!song.attached(*song.clipById(one)) && song.clipById(two)->target.key.orphan==one);
    roundTrip(song);
    const auto orphaned=song;
    CHECK(h.undo() && song==before && song.attached(*song.clipById(one)));
    CHECK(h.redo() && song==orphaned);
    song.rack.routing.groups.front().name="Pre-Master";
    CHECK(!song.attached(*song.clipById(two)));
    bind(song,key,2*PPQ,3*PPQ);roundTrip(song);
    std::erase_if(song.automation,[&](auto& c){return c.id==one;});
    roundTrip(song); // surviving Missing clip retains its retired anchor.
    auto plain=Song::blank();
    bind(plain,stripKey(Master,Native::Pan));
    roundTrip(plain);
    const auto plainText=encode(plain);
    CHECK(plainText.find("noteGroups")==std::string::npos);
    auto downgrade=plainText.substr(0,plainText.find(",\"extensions\":"))+"}\n";
    downgrade.replace(downgrade.find("\"schema\":17"),11,"\"schema\":16");
    reject([&]{decode(downgrade);});
}
void owners(){
    History h;auto& s=h.song;s=Song::blank();
    const auto master=stripKey(Master,Native::Pan);
    const auto group=stripKey(FirstBus,Native::Pan);
    const auto track=stripKey(MaxTracks-1,Native::Pan);
    const int first=bind(s,master);
    CHECK(!s.control(group) && !s.control(track) && !s.trackCount());
    CHECK(s.activate(MaxTracks-1));s.tracks.back().name="Layer";
    s.tracks.back().balance=25;
    s.rack.routing.groups.front().name="Submix";
    const auto second=bind(s,track),third=bind(s,group);
    CHECK(s.clipById(first)->target!=s.clipById(second)->target);
    CHECK(s.clipById(third)->target!=s.clipById(first)->target);
    CHECK(s.clipById(second)->info.initial==-50);
    const auto untouched=s;
    CHECK(!s.placeControl(track,*s.control(track),0,Step) && s==untouched);
    CHECK(s.rack.removeBus(FirstBus) && h.commit(untouched));
    const auto lost=*s.clipById(third);
    CHECK(lost.target.key.orphan==third && !s.attached(lost) && lost.info.source=="Submix");
    CHECK(s.removeTrack(MaxTracks-1) && s.activate(MaxTracks-1));
    CHECK(s.clipById(second)->target.key.orphan && !s.find(controlTarget(track)));
    CHECK(s.clipById(first)->target==controlTarget(master));
    s.rack.routing.groups.front().name="Submix";
    CHECK(s.valid() && *s.clipById(third)==lost && !s.attached(lost));
    bind(s,group);
    CHECK(h.undo() && s==untouched && h.redo() && *s.clipById(third)==lost);
}
void slotsTest(){
    History h;auto& s=h.song;
    auto& bus=s.rack.bus[0];
    const int a=bus.append(Fx::Delay),b=bus.append(Fx::Delay);
    CHECK(a>0 && b>a);
    bus.find(b)->mix=27;
    const auto mix=insertKey(0,*bus.find(b),Native::Mix);
    const auto power=insertKey(0,*bus.find(b),Native::Bypass);
    const int id=bind(s,mix),adjacent=bind(s,mix,PPQ,2*PPQ);
    const int gate=bind(s,power);
    CHECK(s.clipById(id)->info.initial==27 && s.clipById(gate)->keys[0].hold);
    CHECK(bus.move(b,0) && s.valid() && s.attached(*s.clipById(id)));
    const auto before=s;
    const int c=bus.replace(b,Fx::Delay);
    CHECK(c!=b && c>0 && h.commit(before));
    CHECK(!s.find(controlTarget(mix)) && !s.find(controlTarget(power,true)));
    CHECK(s.clipById(id)->target.key.orphan==id && s.clipById(adjacent)->target==s.clipById(id)->target);
    CHECK(s.clipById(gate)->target.key.orphan==gate && !s.attached(*s.clipById(gate)));
    CHECK(compile(s).motion[0].empty());
    auto old=s;
    CHECK(h.undo() && s==before && h.redo() && s==old);
    CHECK(s.removeTrack(0) && s.activate(0));
    CHECK(bus.append(Fx::Delay)==a && bus.append(Fx::Delay)==b);
    CHECK(!s.find(controlTarget(mix)) && s.valid());
    bind(s,mix);CHECK(compile(s).motion[0].size()==1);
    auto malformed=s;
    malformed.automation.back().target.key.instance=777;
    CHECK(!malformed.valid());
    malformed=s;malformed.automation.back().target.key.type=int(Fx::Eq);CHECK(!malformed.valid());
    malformed=s;malformed.automation.back().info.maximum=std::numeric_limits<double>::quiet_NaN();CHECK(!malformed.valid());
    malformed=s;malformed.automation.back().target.owner=1;CHECK(!malformed.valid());
    malformed=s;malformed.automation[2].target.key.orphan=s.tracks[0].clips[0].id;CHECK(!malformed.valid());
    malformed=s;malformed.automation[2].keys.front().value=1;CHECK(!malformed.valid());
}
void wire(){
    History h;auto& s=h.song;s=Song::blank();
    CHECK(s.activate(1));s.tracks[1].name="Синт 🎶";
    auto ref=std::make_shared<VstBinding>(VstBinding{std::string(32,'1'),std::string(64,'a'),{1}});
    s.tracks[1].external.binding=ref;s.tracks[1].externalFx.source.binding=ref;
    const auto key=ControlKey::make(1,DeviceKind::VstInstrument,0);
    const auto fx=ControlKey::make(1,DeviceKind::VstInsert,UINT32_MAX-1);
    const ControlInfo info{"Attack","ms",ref->classId+":"+ref->binarySha,0,1,.003125};
    CHECK(s.valid() && s.placeControl(key,info,Step,PPQ));
    CHECK(s.placeControl(fx,info,0,PPQ));
    const auto before=s;
    s.orphanSource(1);
    s.tracks[1].external.binding=std::make_shared<VstBinding>(*ref);
    CHECK(h.commit(before));
    CHECK(s.find(controlTarget(fx)) && !s.find(controlTarget(key)));
    CHECK(h.undo() && s==before && h.redo() && !s.find(controlTarget(key)));
    CHECK(s.placeControl(key,info,Step,PPQ));
    CHECK(s.valid() && s.find(controlTarget(fx)) && s.find(controlTarget(key)));
    CHECK(s.activate(2));
    auto ay=std::make_shared<AyBinding>(AyBinding{"org.example.test",std::string(64,'c'),{1}});
    s.tracks[2].ay.binding=ay;
    const auto ayKey=ControlKey::make(2,DeviceKind::AyInstrument,UINT32_MAX);
    const ControlInfo ayInfo{"Pitch","st",ay->id+":"+ay->binarySha,-3.125,7.625,-1.2};
    CHECK(!s.placeControl(ControlKey::make(2,DeviceKind::AyInstrument,0),ayInfo,Step,PPQ));
    CHECK(s.placeControl(ayKey,ayInfo,Step,PPQ) && s.valid());
    CHECK(s.place(Tempo,0,PPQ,-1));
    roundTrip(s);
    std::ostringstream stream;
    writeControlBindings(stream,s);
    const auto wire=stream.str();
    CHECK(wire.find("4294967294,")!=std::string::npos && wire.find("4294967295,")!=std::string::npos);
    const auto parse=[&](std::string_view text){
        auto copy=s;
        for(auto& c:copy.automation)if(bound(c.target)){c.target.key={};c.info={};}
        readControlBindings(text,copy);
        if(!text.empty() || !copy.valid())throw std::runtime_error("invalid binding");
        return copy;
    };
    CHECK(parse(wire)==s);
    const auto test=[&](std::string from,std::string to){
        auto i=wire.find(from);CHECK(i!=std::string::npos);
        auto bad=wire;bad.replace(i,from.size(),to);reject([&]{parse(bad);});
    };
    test("4294967295","0"); // AY parameter zero is reserved even when reading a file.
    const auto full=encode(s);
    auto malformed=full;
    malformed.replace(full.find("4294967295"),10,"0");
    reject([&]{decode(malformed);});
    for(auto invalid:{"4294967296","04294967294","+1","-1","4294967295","0x1"})test("4294967294",invalid);
    for(auto invalid:{"7ff0000000000000","fff0000000000000","7ff9000000000000","000000000000000","NAN"})
        test("0000000000000000",invalid);
    for(auto invalid:{"00","f","ff","c0a0","1b","eda080","010","GG"})
        test("41747461636b",invalid);
    test("\"version\":1","\"version\":2");test("\"clips\"","\"extra\"");
    reject([&]{parse("{\"version\":1,\"clips\":[]}");});
    reject([&]{parse(wire.substr(0,wire.size()-1));});
    reject([&]{parse(wire+wire);});
}
void fieldTable(){
    auto s=Song::blank();
    auto& bus=s.rack.bus[Master];
    for(const auto& item:FxCatalog){
        const int id=bus.append(item.type);CHECK(id);
        const auto& slot=*bus.find(id);
        auto inspect=[&](const NativeField& field){
            if(field.type!=item.type)return;
            auto key=insertKey(Master,slot,field.field);
            auto info=s.control(key);CHECK(info && info->valid());
            CHECK(info->initial==double(field.read(slot.settings))/field.divisor);
            CHECK(info->encode(info->minimum)==0 && info->encode(info->maximum)==ControlScale);
            for(int value:{field.minimum,field.maximum}){
                auto settings=slot.settings;
                field.write(settings,value);
                CHECK(field.read(settings)==value && std::visit([](const auto& p){return p.valid();},settings));
            }
            bind(s,key);
        };
        for(auto& f:InsertFields)inspect(f);
        for(auto& eq:EQFields)for(auto& f:eq)inspect(f);
        bind(s,insertKey(Master,slot,Native::Mix));
        if(item.type!=Fx::Neptunia)bind(s,insertKey(Master,slot,Native::Bypass));
    }
    roundTrip(s);
    CHECK(s.automation.size()==InsertFields.size()+7*4+FxCatalog.size()*2-1);
}
}
int main(){
    owners();slotsTest();fieldTable();wire();bindingSection();mixedMigration();
    std::cout<<"Automation bindings: typed strips; stable slots; orphan, undo and reuse; native parameter table\n";
}
