// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "fx.hpp"
#include "../../control_binding.hpp"
#include <string_view>
#include <type_traits>

namespace ayaori::devices {
// Stable parameter IDs, independent of editor ordering, translated labels
// and the position of an insert in the strip. Values 1–9 are reserved for
// the common surface; each processor owns a separate ID range.
enum class Native : uint32_t {
    Gain=1, Pan=2, Mute=3, Mix=4, Bypass=5, Level=6,
    Trim=101, Balance=102, Width=103, Mono=104,
    Band=200, // 200 + zero-based band * 10 + field (0–3)
    Time=301, Division=302, Feedback=303, Dry=304, Wet=305, Sync=306, Ping=307,
    PreDelay=401, Decay=402, Damping=403, RoomMix=404,
    Threshold=501, Ratio=502, Knee=503, Attack=504, Release=505, Makeup=506,
    Input=601, Ceiling=602, LimitRelease=603,
    Transpose=8201, Formant=8202, Correction=8203, Speed=8204, Glide=8205,
    Auto=8206, Tonic=8207, Scale=8208
};
constexpr ControlKey stripKey(int bus,Native field) noexcept {
    return ControlKey::make(bus,DeviceKind::Strip,uint32_t(field));
}
inline ControlKey insertKey(int bus,const Slot& slot,Native field) noexcept {
    return ControlKey::make(bus,DeviceKind::Insert,uint32_t(field),slot.id,int(slot.type()));
}
struct NativeField {
    Fx type;
    Native field;
    std::string_view widget,title,unit;
    int minimum,maximum,divisor;
    bool stepped;
    int (*read)(const Parameters&) noexcept;
    void (*write)(Parameters&,int) noexcept;
};
template<class T,auto member>
constexpr NativeField field(Fx type,Native id,std::string_view widget,std::string_view title,
                            std::string_view unit,int low,int high,int divisor=1,bool steps=false){
    return {type,id,widget,title,unit,low,high,divisor,steps,
        [](const Parameters& p) noexcept -> int {return std::get<T>(p).*member;},
        [](Parameters& p,int v) noexcept {std::get<T>(p).*member=v;}};
}
template<int band,auto member>
constexpr NativeField eqField(int index,std::string_view widget,std::string_view title,
                              std::string_view unit,int low,int high,int divisor=1,bool steps=false){
    return {Fx::Eq,Native(uint32_t(Native::Band)+band*10+index),widget,title,unit,low,high,divisor,steps,
        [](const Parameters& p) noexcept {return int(std::get<Equalizer>(p).bands[band].*member);},
        [](Parameters& p,int v) noexcept {
            auto& target=std::get<Equalizer>(p).bands[band].*member;
            target=static_cast<std::remove_reference_t<decltype(target)>>(v);
        }};
}
template<int i>
constexpr auto eqFields(){
    return std::array{
        eqField<i,&Band::hz>(0,"eqHz","Frequency","Hz",20,20000),
        eqField<i,&Band::gainDb10>(1,"eqGain","Gain","dB",-180,180,10),
        eqField<i,&Band::q100>(2,"eqQ","Q","",10,1200,100),
        eqField<i,&Band::type>(3,"filterType","Type","",0,7,1,true)};
}
inline constexpr auto EQFields=std::array{eqFields<0>(),eqFields<1>(),eqFields<2>(),eqFields<3>(),
                                        eqFields<4>(),eqFields<5>(),eqFields<6>()};
inline constexpr auto InsertFields=std::array{
    field<Utility,&Utility::gainDb10>(Fx::Utility,Native::Trim,"trim","Trim","dB",-600,120,10),
    field<Utility,&Utility::balance>(Fx::Utility,Native::Balance,"balance","Balance","%",-100,100),
    field<Utility,&Utility::width>(Fx::Utility,Native::Width,"width","Width","%",0,200),
    field<Utility,&Utility::mono>(Fx::Utility,Native::Mono,"mono","Mono","",0,1,1,true),
    field<Delay,&Delay::ms>(Fx::Delay,Native::Time,"delayTime","Time","ms",1,2000),
    field<Delay,&Delay::ticks>(Fx::Delay,Native::Division,"noteDivision","Division","ticks",80,3840,1,true),
    field<Delay,&Delay::feedback>(Fx::Delay,Native::Feedback,"feedback","Feedback","%",0,95),
    field<Delay,&Delay::dry>(Fx::Delay,Native::Dry,"dry","Dry","%",0,100),
    field<Delay,&Delay::wet>(Fx::Delay,Native::Wet,"wet","Wet","%",0,100),
    field<Delay,&Delay::sync>(Fx::Delay,Native::Sync,"delaySync","Sync","",0,1,1,true),
    field<Delay,&Delay::pingPong>(Fx::Delay,Native::Ping,"pingPong","Ping-pong","",0,1,1,true),
    field<Reverb,&Reverb::preMs>(Fx::Room,Native::PreDelay,"preDelay","Pre-delay","ms",0,150),
    field<Reverb,&Reverb::decayMs>(Fx::Room,Native::Decay,"decay","Decay","ms",150,8000),
    field<Reverb,&Reverb::damping>(Fx::Room,Native::Damping,"damping","Damping","%",0,100),
    field<Reverb,&Reverb::mix>(Fx::Room,Native::RoomMix,"roomMix","Mix","%",0,100),
    field<Compressor,&Compressor::thresholdDb10>(Fx::Dynamics,Native::Threshold,"threshold","Threshold","dB",-600,0,10),
    field<Compressor,&Compressor::ratio10>(Fx::Dynamics,Native::Ratio,"ratio","Ratio",":1",10,200,10),
    field<Compressor,&Compressor::kneeDb10>(Fx::Dynamics,Native::Knee,"knee","Knee","dB",0,240,10),
    field<Compressor,&Compressor::attackMs10>(Fx::Dynamics,Native::Attack,"attack","Attack","ms",1,2000,10),
    field<Compressor,&Compressor::releaseMs>(Fx::Dynamics,Native::Release,"release","Release","ms",5,2000),
    field<Compressor,&Compressor::makeupDb10>(Fx::Dynamics,Native::Makeup,"makeup","Makeup","dB",-120,180,10),
    field<Limiter,&Limiter::inputDb10>(Fx::Limiter,Native::Input,"limitInput","Input","dB",-180,180,10),
    field<Limiter,&Limiter::ceilingDb10>(Fx::Limiter,Native::Ceiling,"limitCeiling","Ceiling","dB",-240,0,10),
    field<Limiter,&Limiter::releaseMs>(Fx::Limiter,Native::LimitRelease,"limitRelease","Release","ms",5,2000),
    field<Neptunia,&Neptunia::transposeCents>(Fx::Neptunia,Native::Transpose,"voiceTranspose","Transpose","st",-1200,1200,100),
    field<Neptunia,&Neptunia::formantCents>(Fx::Neptunia,Native::Formant,"voiceFormant","Formant","st",-1200,1200,100),
    field<Neptunia,&Neptunia::correction>(Fx::Neptunia,Native::Correction,"voiceCorrection","Correction","%",0,100),
    field<Neptunia,&Neptunia::speedMs>(Fx::Neptunia,Native::Speed,"voiceSpeed","Speed","ms",0,500),
    field<Neptunia,&Neptunia::glideMs>(Fx::Neptunia,Native::Glide,"voiceGlide","Glide","ms",0,500),
    field<Neptunia,&Neptunia::chromatic>(Fx::Neptunia,Native::Auto,"voiceChromatic","Auto","",0,1,1,true),
    field<Neptunia,&Neptunia::tonic>(Fx::Neptunia,Native::Tonic,"voiceMixerTonic","Tonic","",0,11,1,true),
    field<Neptunia,&Neptunia::scale>(Fx::Neptunia,Native::Scale,"voiceMixerScale","Scale","",0,3,1,true)
};
inline const NativeField* nativeField(Fx type,uint32_t id) noexcept {
    if(type==Fx::Eq && id>=200 && id<270 && id%10<4)return &EQFields[(id-200)/10][id%10];
    for(const auto& item:InsertFields)if(type==item.type && uint32_t(item.field)==id)return &item;
    return nullptr;
}
}
