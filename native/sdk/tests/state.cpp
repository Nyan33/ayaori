// SPDX-License-Identifier: GPL-3.0-only
#include "check.hpp"
using namespace tests;
namespace {
void exercise(const Module& reed,const Module& trim) {
    Instance r(reed,48000),t(trim,48000);
    check(r.set(1001,.84f) && r.set(1002,.95f) && t.set(3001,.3f) && t.set(3002,.71f) &&
          t.set(3003,1),"set values");
    auto a=r.save(),b=t.save();
    check(a.size()==28 && b.size()==36,"unexpected state size");
    for(auto* inst:{&r,&t}){
        auto original=inst->save();
        check(!inst->set(0,.1f) && !inst->set(inst->api().parameters[0].id,INFINITY),"invalid set");
        reject([&]{inst->get(0);});
        for(size_t n=0;n<original.size();n++)
            check(!inst->load(std::span(original).first(n)),"accepted truncated state");
        auto bad=original;bad.push_back(0);check(!inst->load(bad),"trailing bytes");
        bad=original;bad[4]=2;check(!inst->load(bad),"new schema");
        bad=original;std::copy_n(bad.begin()+12,4,bad.begin()+20);check(!inst->load(bad),"duplicate ID");
        bad=original;std::fill_n(bad.begin()+16,4,0xff);check(!inst->load(bad),"not finite");
        bad=original;bad[15]^=1;check(!inst->load(bad),"unknown parameter ID");
        bad.resize(AY_MAX_STATE+1);check(!inst->load(bad),"oversized state");
        check(inst->save()==original,"corrupt state did damage");
        std::swap_ranges(original.begin()+12,original.begin()+20,original.begin()+20);
        check(inst->load(original) && inst->save()!=original,"parameter order dependence");
    }
    check(!r.load(b) && !t.load(a) && r.save()==a && t.save()==b,"foreign state");
    check(!t.set(3003,.25f),"fractional switch");
    Notes n;n.midi(0,0x90,67,90);n.midi(4000,0x80,67,0);
    Chain first(r,t,n.events);auto reference=render(first,6000);
    Instance restored(reed,48000),insert(trim,48000);
    Chain second(restored,insert,n.events);check(render(second,6000)!=reference,"patch no audible change");
    check(restored.load(a) && insert.load(b),"reopen");
    second.restart();check(render(second,6000,{3,13,256,7})==reference,"restored PCM differs");
    check(restored.get(1002)==.95f && insert.get(3001)==.3f && insert.get(3003)==1,"recall mismatch");
    std::cout<<"State: Reed 28 B, Trim 36 B, 6000 frames identical after recreate; malformed patches preserve controls\n";
}
}
int main(int argc,char** argv){return run(argc,argv,exercise);}
