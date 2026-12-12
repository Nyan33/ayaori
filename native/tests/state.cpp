// SPDX-License-Identifier: GPL-3.0-only
#include "audio.hpp"
#include "aychip.hpp"
#include <limits>
using namespace qa;
using namespace aychip;
static void test(const Module& m) {
    auto& api=*m.api;
    Instance s(m,48000),restored(m,48000),alt(m,44100);
    auto initial=s.save();
    U checked=0;
    for(U p=0;p<api.patch_count;++p) for(U lane=0;lane<api.lane_count;++lane) {
        auto& preset=api.patches[p];
        if(!(preset.lanes&(1u<<lane))) {
            auto before=s.save();
            check(api.patch(s.data,lane,preset.id)==AY_INVALID && s.save()==before,"wrong patch lane");
            continue;
        }
        check(api.load(s.data,initial.data(),U(initial.size()))==AY_OK,"reset state");
        patch(s,lane,preset.id);
        auto state=s.save();
        check(api.load(restored.data,state.data(),U(state.size()))==AY_OK &&
              restored.save()==state,"preset round trip");
        check(api.load(alt.data,state.data(),U(state.size()))==AY_OK &&
              alt.save()==state,"sample-rate dependent preset");
        auto audio=render(s,12000,{on(lane,60)});
        check(rms(audio)>.0005,"silent factory preset");
        check(audio==render(restored,12000,{on(lane,60)},{1,47,247}),"different patch recall");
        ++checked;
    }
    auto prior=s.save();
    auto invalid=[&](std::vector<uint8_t> bytes) {
        check(api.load(s.data,bytes.data(),U(bytes.size()))==AY_INVALID && s.save()==prior,"invalid state accepted");
    };
    for(U pos:{0u,4u,8u,12u,16u,20u,U(prior.size()-1)}) {auto bad=prior;bad[pos]^=127;invalid(bad);}
    auto shortState=prior;shortState.pop_back();invalid(shortState);
    auto extra=prior;extra.push_back(7);invalid(extra);
    for(int why:{0,1,2}) {
        auto bad=prior;
        if(!why) std::copy_n(bad.data()+20,12,bad.data()+32);
        else if(why==1) std::fill_n(bad.data()+28,4,0xff);
        else std::fill_n(bad.data()+24,4,0xff);
        auto crc=bad.data()+bad.size()-4;
        put(crc,hash({bad.data(),bad.size()-4}));
        invalid(bad);
    }
    check(!api.save(s.data,prior.data(),U(prior.size()-1)),"short write");
    check(api.set(s.data,AY_GLOBAL,level,std::numeric_limits<float>::quiet_NaN())==AY_INVALID,"NaN");
    check(api.set(s.data,AY_GLOBAL,region,.5f)==AY_INVALID,"fractional enum");
    check(api.patch(s.data,AY_GLOBAL,1)==AY_INVALID,"invalid lane");
    check(api.set(s.data,0,level,.5f)==AY_INVALID,"bad parameter scope");
    check(!api.create(7999) && !api.create(192001),"invalid rate");
    check(api.load(s.data,initial.data(),U(initial.size()))==AY_OK,"initial state");
    auto control=render(s,24000,{on()});
    api.reset(s.data);
    auto gated=render(s,24000,{on(),edit(AY_GLOBAL,level,0,6597),edit(AY_GLOBAL,level,.78f,9341)});
    for(U i=0;i<24000;i++) for(U c=0;c<2;++c) {
        U index=i*2+c;
        check(gated[index]==((i>=6597 && i<9341)?0:control[index]),"parameter timing");
    }
    int tested=0;
    for(U i=0;i<api.param_count;i++) {
        auto& p=api.params[i];
        U lane=p.lanes?U(std::countr_zero(p.lanes)):AY_GLOBAL;
        set(s,lane,p.id,p.minimum);
        check(get(s,lane,p.id)==p.minimum,"minimum");
        auto update=edit(lane,p.id,p.maximum);
        float sample[2]{};
        auto rc=api.render(s.data,sample,1,&update,1);
        if(p.flags&AY_AUTOMATE) {
            check(rc==AY_OK && get(s,lane,p.id)==p.maximum,"live parameter");++tested;
        } else check(rc==AY_INVALID,"offline-only parameter changed");
    }
    std::cout<<api.name<<" "<<checked<<" patch/lane pairs, "<<tested
             <<" automatable IDs, offsets 6597..9340 and corrupt states passed\n";
}
int main(int argc,char** argv){return run(argc,argv,test);}
