// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <iterator>
#include <array>
#include <string_view>

namespace ayaori::devices {
// One small, bounded, ordered chain per instrument. This is intentionally
// not an FxBus: patch actions never modify the track inserts or their IDs.
struct KinuFxSpec {
    struct Knob {
        std::string_view name,unit;
        int minimum,maximum,initial,scale=1;
        bool log=false;
    };
    std::string_view name;
    int mix;
    std::array<Knob,4> knobs;
};
inline constexpr KinuFxSpec KinuFxTypes[]={
    {"Saturator",72,{{
        {"Drive"," dB",0,300,142,10},{"Bias"," %",-100,100,7},
        {"Tone"," Hz",160,18000,8900,1,true},{"Output"," dB",-300,60,-94,10}
    }}},
    {"Chorus",34,{{
        {"Rate"," Hz",5,800,48,100,true},{"Depth"," ms",1,100,36,10},
        {"Width"," %",0,100,70},{"Delay"," ms",12,30,17}
    }}},
    {"Equalizer",100,{{
        {"Low"," dB",-180,180,21,10},{"Mid"," dB",-180,180,-25,10},
        {"Frequency"," Hz",120,9500,820,1,true},{"High"," dB",-180,180,27,10}
    }}},
    {"Delay",22,{{
        {"Time"," ms",1,2000,310,1,true},{"Feedback"," %",0,93,33},
        {"Tone"," Hz",300,18000,5400,1,true},{"Width"," %",0,200,118}
    }}},
    {"Reverb",17,{{
        {"Pre-delay"," ms",0,150,18},{"Decay"," ms",150,8000,1840,1,true},
        {"Damping"," %",0,100,51},{"Width"," %",0,200,110}
    }}},
    {"Compressor",78,{{
        {"Threshold"," dB",-600,0,-240,10},{"Ratio"," : 1",10,200,32,10},
        {"Attack"," ms",1,2000,60,10,true},{"Release"," ms",5,2000,137,1,true}
    }}}
};
struct KinuInsert {
    enum Type { Drive=1,Chorus,Eq,Delay,Room,Comp };
    int id{},type{},mix{};
    bool enabled{};
    std::array<int,4> params{};
    static constexpr int maxId=1000000000;
    static constexpr bool supported(int effect){return effect>=1&&effect<=int(std::size(KinuFxTypes));}
    const KinuFxSpec& spec() const noexcept {return KinuFxTypes[type-1];}
    bool valid() const noexcept {
        if(id<=0||id>=maxId||!supported(type)||mix<0||mix>100)return false;
        for(int i=0;i<4;++i){
            auto& def=spec().knobs[i];
            if(params[i]<def.minimum||params[i]>def.maximum)return false;
        }
        return true;
    }
    bool operator==(const KinuInsert&) const=default;
};
struct KinuFx {
    static constexpr int capacity=8;
    int next=1,count=0;
    std::array<KinuInsert,capacity> slotsByOrder{};
    bool operator==(const KinuFx&) const=default;
    int index(int id) const noexcept {
        for(int i=0;i<count;++i)if(slotsByOrder[i].id==id)return i;
        return -1;
    }
    int append(int type) noexcept {
        if(count>=capacity||next>=KinuInsert::maxId||!KinuInsert::supported(type))return 0;
        auto& fx=slotsByOrder[count++];
        fx.id=next++;fx.type=type;fx.enabled=true;fx.mix=fx.spec().mix;
        for(int i=0;i<4;++i)fx.params[i]=fx.spec().knobs[i].initial;
        return fx.id;
    }
    bool remove(int id) noexcept {
        int i=index(id);if(i<0)return false;
        for(;i<count-1;++i)slotsByOrder[i]=slotsByOrder[i+1];
        slotsByOrder[--count]={};return true;
    }
    bool move(int id,int to) noexcept {
        auto i=index(id);if(i<0||i==to||to<0||to>=count)return false;
        int direction=to>i?1:-1;
        for(;i!=to;i+=direction)std::swap(slotsByOrder[i],slotsByOrder[i+direction]);
        return true;
    }
    bool valid() const noexcept {
        if(count<0||count>capacity||next<1||next>KinuInsert::maxId)return false;
        for(int i=0;i<count;++i){
            auto& fx=slotsByOrder[i];
            if(!fx.valid()||fx.id>=next||index(fx.id)!=i)return false;
        }
        for(int i=count;i<capacity;++i)if(slotsByOrder[i]!=KinuInsert{})return false;
        return true;
    }
};
} // namespace ayaori::devices
