// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include "src/devices/native_fields.hpp"
#include <algorithm>
#include <cmath>

namespace ayaori {
namespace {
using namespace devices;
std::optional<ControlInfo> nativeControl(const Song& song,ControlKey key){
    const int bus=key.bus();
    if(bus<0)return {};
    const auto& rack=song.rack;
    if(!key.orphan && !rack.routing.exists(bus))return {};
    if(!key.orphan && bus<Master && (!song.tracks[bus].active || rack.instruments[bus].midiPort))return {};
    auto id=Native(key.parameter);
    if(key.device==DeviceKind::Strip && !key.type && !key.instance){
        if(id==Native::Pan){
            const int pan=bus==Master?rack.routing.masterPan:
                bus>=FirstBus?rack.routing.groups[bus-FirstBus].pan:song.tracks[bus].balance;
            return ControlInfo{"Pan","%","",-100,100,2.*pan-100};
        }
        // Gain and mute on ordinary tracks already have a legacy address.
        if(id==Native::Gain && bus>=Master){
            const auto v=bus==Master?song.master:rack.routing.groups[bus-FirstBus].gain;
            return ControlInfo{"Gain","%","",0,100,double(v)};
        }
        if(id==Native::Mute && bus>=FirstBus)
            return ControlInfo{"Mute","","",0,1,double(rack.routing.groups[bus-FirstBus].mute),1};
        return {};
    }
    if(key.device==DeviceKind::SoundFont && bus<Master && !key.type && !key.instance &&
       id==Native::Level && (key.orphan || rack.instruments[bus].font))
        return ControlInfo{"Level","dB","",-60,6,rack.instruments[bus].levelDb10/10.};
    if(key.device!=DeviceKind::Insert || key.instance<=0 || key.instance>=MaxFxId)return {};
    const auto* slot=rack.bus[bus].find(key.instance);
    Slot detached;
    if(key.orphan){
        const auto* fx=describeFx(Fx(key.type));
        if(!fx)return {};
        detached.settings=fx->make();
        slot=&detached;
    }
    if(!slot || key.type!=int(slot->type()))return {};
    if(id==Native::Mix)return ControlInfo{"Slot mix","%","",0,100,double(slot->mix)};
    if(id==Native::Bypass && slot->type()!=Fx::Neptunia)
        return ControlInfo{"Bypass","","",0,1,double(!slot->enabled()),1};
    auto* entry=nativeField(slot->type(),key.parameter);
    if(!entry)return {};
    const auto divisor=double(entry->divisor);
    std::string name(entry->title);
    if(slot->type()==Fx::Eq)name="Band "+std::to_string((key.parameter-200)/10+1)+" "+name;
    return ControlInfo{name,std::string(entry->unit),"",entry->minimum/divisor,
        entry->maximum/divisor,entry->read(slot->settings)/divisor,entry->stepped?entry->maximum-entry->minimum:0};
}
bool matches(const ControlInfo& a,const ControlInfo& b){
    return a.minimum==b.minimum && a.maximum==b.maximum && a.steps==b.steps &&
           a.name==b.name && a.unit==b.unit && a.identity==b.identity;
}
bool externalPresent(const Song& song,ControlKey key,const ControlInfo& info){
    const int t=key.bus();
    if(t<0 || t>=MaxTracks || !song.tracks[t].active || key.instance || key.type || key.orphan)return false;
    const auto& track=song.tracks[t];
    if(key.device==DeviceKind::AyInstrument){
        const auto& ref=track.ay.binding;
        return ref && info.identity==ref->id+":"+ref->binarySha;
    }
    if(key.device!=DeviceKind::VstInstrument && key.device!=DeviceKind::VstInsert)return false;
    const auto& ref=key.device==DeviceKind::VstInstrument?track.external.binding:track.externalFx.source.binding;
    return ref && key.parameter!=UINT32_MAX && info.identity==ref->classId+":"+ref->binarySha;
}
}

std::optional<ControlInfo> Song::control(ControlKey key) const {
    if(key.bus()<0)return {};
    if(!key.external() && !key.orphan)return nativeControl(*this,key);
    for(const auto& clip:automation)if(clip.target.key==key && bound(clip.target))return clip.info;
    return {};
}
bool Song::attached(const Automation& clip) const {
    const auto& key=clip.target.key;
    if(!bound(clip.target))return true;
    if(key.orphan)return false;
    if(key.external())return externalPresent(*this,key,clip.info);
    const auto expected=nativeControl(*this,key);
    return expected && matches(*expected,clip.info);
}
namespace {
std::string ownerName(const Song& song,int bus){
    if(bus<0 || bus>=devices::BusCount)return {};
    if(bus==devices::Master)return "Master";
    if(bus>=devices::FirstBus)return song.rack.routing.groups[bus-devices::FirstBus].name;
    return song.tracks[bus].name.empty()?"Track "+std::to_string(bus+1):song.tracks[bus].name;
}
ControlInfo legacyMeta(Target legacy,double initial){
    const auto* d=describe(legacy);
    if(!d || !legacy.owner || bound(legacy))return {};
    std::string name;
    for(const wchar_t* c=d->name;*c && *c!='(';++c)name.push_back(char(*c));
    if(!name.empty() && name.back()==' ')name.pop_back();
    if(isKinu(legacy.param))name="Kinu · "+name;
    return {name,d->stepped?"":legacy.param==Param::Cutoff?"Hz":"%","",
            double(d->min),double(d->max),initial,d->stepped?1:0};
}
bool validExternalIdentity(const ControlKey& key,const ControlInfo& info){
    if(key.kind!=OwnerKind::Track || key.instance || key.type)return false;
    const auto& text=info.identity;
    const auto separator=text.find(':');
    if(separator==std::string::npos || !VstBinding::hex(std::string_view(text).substr(separator+1),64))return false;
    if(key.device!=DeviceKind::AyInstrument)
        return key.parameter!=UINT32_MAX && VstBinding::hex(std::string_view(text).substr(0,separator),32);
    if(!key.parameter)return false; // ABI2 reserves zero; VST3 does not.
    AyBinding probe;probe.id=text.substr(0,separator);probe.binarySha=text.substr(separator+1);
    probe.state.push_back(1);
    return probe.valid();
}
}
bool Song::validControl(const Automation& clip) const {
    const auto& key=clip.target.key;
    if(!bound(clip.target) || clip.info.source.empty() || key.bus()<0 || key.orphan<0 || key.orphan>=nextId)return false;
    if(key.orphan && key.kind==OwnerKind::Master && key.device==DeviceKind::Strip)return false;
    if(key.external()){
        if(!validExternalIdentity(key,clip.info) || (!key.orphan && !attached(clip)))return false;
    }else if(key.device==DeviceKind::Legacy){
        if(!key.orphan || key.instance || key.type || key.kind!=OwnerKind::Track ||
           key.parameter>uint32_t(Param::Macro4))return false;
        const auto expected=legacyMeta({Param(key.parameter),key.owner},clip.info.initial);
        if(expected.name.empty() || !matches(expected,clip.info))return false;
    }else{
        const auto expected=nativeControl(*this,key);
        if(!expected || !matches(*expected,clip.info))return false;
    }
    for(const auto* pool:{&automation,&retainedAutomation})for(const auto& other:*pool){
        if(other.id==clip.id)continue;
        if(key.orphan && other.id==key.orphan && other.target.key!=key)return false;
        if(key==other.target.key && !matches(other.info,clip.info))return false;
    }
    return true;
}
void Song::orphanSource(int track){
    // User-confirmed source replacement, not preset loading or relinking.
    // The existing strip, its inserts and every other track stay bound.
    orphanLegacy(track,true);
    for(auto kind:{DeviceKind::AyInstrument,DeviceKind::VstInstrument,DeviceKind::SoundFont})
        orphanOwner(track,kind);
}
void Song::orphanOwner(int bus,DeviceKind device){
    for(auto* pool:{&automation,&retainedAutomation})for(auto& clip:*pool){
        auto& key=clip.target.key;
        if(!bound(clip.target) || key.orphan || key.bus()!=bus ||
           (device!=DeviceKind{} && key.device!=device))continue;
        const auto previous=key;
        for(auto* others:{&automation,&retainedAutomation})for(auto& part:*others)if(part.target.key==previous){
            part.info.source=ownerName(*this,bus);
            part.target.key.orphan=clip.id;
            part.lane=-1;
        }
    }
}
void Song::orphanLegacy(int track,bool synthOnly){
    for(auto* pool:{&automation,&retainedAutomation})for(auto& clip:*pool){
        const auto t=clip.target;
        if(t.owner!=track+1 || bound(t) || (synthOnly && !isKinu(t.param)))continue;
        auto info=legacyMeta(t,baseValue(t));
        info.source=ownerName(*this,track);
        auto key=ControlKey::make(track,DeviceKind::Legacy,uint32_t(t.param));
        key.orphan=clip.id;
        for(auto* others:{&automation,&retainedAutomation})for(auto& part:*others)if(part.target==t){
            for(auto& knot:part.keys)knot.value=info.encode(knot.value);
            part.target=controlTarget(key,info.steps!=0);
            part.info=info;
            part.lane=-1;
        }
    }
}
void Song::orphanMissing(const Song& before){
    for(auto* pool:{&automation,&retainedAutomation})for(auto& clip:*pool){
        auto& key=clip.target.key;
        if(!bound(clip.target) || key.orphan || attached(clip))continue;
        // Only a previously valid binding may be detached. Bad new
        // addresses are rejected, never laundered into harmless orphans.
        const auto* prior=before.clipById(clip.id);
        if(!prior)for(const auto& a:before.retainedAutomation)if(a.id==clip.id){prior=&a;break;}
        if(!prior || prior->target!=clip.target || !before.attached(*prior))continue;
        const auto previous=key;
        for(auto* others:{&automation,&retainedAutomation})for(auto& entry:*others)if(entry.target.key==previous){
            entry.info.source=ownerName(before,key.bus());
            entry.target.key.orphan=clip.id;
            entry.lane=-1;
        }
    }
}

int Song::placeControl(ControlKey key,const ControlInfo& info,int first,int end,int lane,ControlSeed seed){
    if(!info.valid() || key.orphan || nextId>=1000000000 || automation.size()>=MaxPlaylistClips)return 0;
    const bool step=info.steps>0;
    const auto t=controlTarget(key,step);
    const int v=seed==ControlSeed::Held && find(t)?value(t,first):info.encode(info.initial);
    Automation clip{nextId,t,{{first,v,step},{end,v,step}},first,end,lane,info};
    clip.info.source=ownerName(*this,key.bus());
    if(!accepts(clip))return 0;
    automation.push_back(std::move(clip));
    return nextId++;
}
ControlBanks prepareControls(const Song& song){
    ControlBanks result;
    for(const auto& clip:song.automation){
        const auto& key=clip.target.key;
        if(!bound(clip.target) || key.orphan)continue;
        auto& bank=result[key.bus()];
        if(std::any_of(bank.begin(),bank.end(),[&](const auto& c){return c.key==key;}))continue;
        auto curve=song.envelope(clip.target);
        bank.push_back({key,clip.info,{std::move(curve->keys)}});
    }
    return result;
}
}
