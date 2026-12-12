// SPDX-License-Identifier: GPL-3.0-only
#include "kinu_player.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ayaori::devices {
void KinuPlayer::prepare(const Plan& plan,int track){
    lanes.clear();
    const auto& inst=plan.rack.instruments[track];
    if(!inst.enabled||!inst.kinu)return;
    patch=*inst.kinu;rate=plan.rate;
    signal.prepare(patch,rate);
    const double level=.50*std::pow(10.,inst.levelDb10/200.);
    std::vector<Voice> notes;
    for(const auto& n:plan.tones){
        if(n.track!=track||n.level<=0)continue;
        int end=n.end+signal.releaseFrames();
        notes.push_back({n.first,n.end,end,end,n.radians/(2*std::numbers::pi),n.level*level,n.glide,n.velocity/127.,n.pitch/127.});
        for(int i=0;i<KinuMacros;++i){
            auto& lane=plan.controls[track][KinuTargets.size()+i];
            auto& initial=notes.back().onset[i];
            initial=patch.macro[i];
            if(lane.empty())continue;
            auto at=std::upper_bound(lane.begin(),lane.end(),n.first,
                [](int first,const ControlTick& tick){return first<tick.first;})-1;
            initial=at->value+at->slope*(n.first-at->first);
        }
    }
    std::stable_sort(notes.begin(),notes.end(),[](auto& a,auto& b){return a.first<b.first;});
    for(auto& note:notes){
        auto it=std::find_if(lanes.begin(),lanes.end(),[&](auto& lane){return lane.back().end<=note.first;});
        if(it!=lanes.end())it->push_back(note);
        else if(lanes.size()<Polyphony)lanes.push_back({note});
        else{
            // The score admits at most 12 held notes, so the oldest release
            // can be faded before this onset without stealing a held note.
            auto& lane=*std::min_element(lanes.begin(),lanes.end(),[](auto& a,auto& b){
                return a.back().off<b.back().off;
            });
            auto& old=lane.back();old.end=note.first;
            old.silence=std::max(old.off,old.end-rate/300);
            lane.push_back(note);
        }
    }
}
void KinuPlayer::mix(const Voice& v,const GainMap& gains,const KinuControls& lanes,int pos,int count,float* out) const noexcept {
    const auto first=std::max(pos,v.first),last=std::min(pos+count,v.end);
    if(first>=last)return;
    auto volume=gains.empty()?nullptr:&*(std::upper_bound(gains.begin(),gains.end(),first,
                                  [](int frame,const auto& tick){return frame<tick.first;})-1);
    const int gate=v.off-v.first;
    KinuFrame controls(patch);
    controls.velocity=v.velocity;controls.key=v.key;controls.onset=v.onset;
    double* fields[]={&controls.morphA,&controls.morphB,&controls.blend,&controls.cutoff,
                      &controls.macro[0],&controls.macro[1],&controls.macro[2],&controls.macro[3]};
    static_assert(std::size(fields)==KinuParams.size());
    std::array<const ControlTick*,KinuParams.size()> segments{};
    for(size_t k=0;k<lanes.size();++k)if(!lanes[k].empty()){
        auto it=std::upper_bound(lanes[k].begin(),lanes[k].end(),first,
            [](int frame,const auto& tick){return frame<tick.first;});
        segments[k]=&*(it-1);
    }
    PitchCurve::Position cursor{};
    if(v.expression)cursor=v.expression->position(first-v.first);
    for(int i=first;i<last;++i){
        int age=i-v.first;
        double phase=age,hz=v.hz,level=v.gain;
        auto expr=cursor.expression;
        if(v.expression){
            phase=cursor.phase;
            cursor=v.expression->position(age+1);
            hz*=cursor.phase-phase;
        }
        if(volume){
            if(i>=volume[1].first)++volume;
            level*=volume->gain+(i-volume->first)*volume->slope;
        }
        for(size_t k=0;k<segments.size();++k)if(auto& segment=segments[k]){
            if(i>=segment[1].first)++segment;
            *fields[k]=segment->value+segment->slope*(i-segment->first);
        }
        if(i>v.silence)level*=double(v.end-i)/(v.end-v.silence);
        auto pair=signal.at(phase*v.hz/rate,hz,age,gate,controls);
        if(v.expression)expr.apply(pair.left,pair.right);
        out[(i-pos)*2]+=float(pair.left*level);
        out[(i-pos)*2+1]+=float(pair.right*level);
    }
}
void KinuPlayer::render(const GainMap& gains,const KinuControls& automation,int first,int frames,float* out) const noexcept {
    std::fill_n(out,size_t(frames)*2,0.f);
    for(const auto& lane:lanes){
        auto it=std::lower_bound(lane.begin(),lane.end(),first,[](auto& v,int f){return v.end<=f;});
        while(it!=lane.end()&&it->first<first+frames)mix(*it++,gains,automation,first,frames,out);
    }
}
} // namespace ayaori::devices
