// SPDX-License-Identifier: GPL-3.0-only
#include "../fx_dsp.hpp"
#include "check.hpp"
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static std::vector<float> swapAt50ms(const FxBus& from, const FxBus& to) {
    constexpr int n=2400;
    ClockMap clock{120,48000,{}};
    std::vector<float> in(2*6*n);
    in[0]=1;in[1]=-.5f;
    BusMeter meters;
    FxChain a,b;
    a.prepare(from,clock.rate);
    b.prepare(to,clock.rate);
    a.process(clock,0,n,in.data(),meters);
    b.continueFrom(a);
    b.process(clock,n,n*5,in.data()+n*2,meters);
    b.reset();
    std::vector<float> after(2*6*n);
    b.process(clock,0,n*6,after.data(),meters);
    CHECK(std::all_of(after.begin(),after.end(),[](float v){return v==0;}));
    return in;
}

int main() {
    const Delay echo{true,false,false,100,720,0,100,50};
    constexpr int tap=4800*2;
    FxBus old;
    const auto a=old.append(echo);
    const auto b=old.append(echo);
    auto normal=swapAt50ms(old,old);
    CHECK(normal[tap]==0 && normal[2*tap]==1);
    // Before the first echo A has a pending impulse; B has received silence.
    // Swapping the two identical effects must move A's memory to the last row.
    auto ordered=old;
    CHECK(ordered.move(a,1) && ordered.index(b)==0);
    auto moved=swapAt50ms(old,ordered);
    CHECK(moved[tap]==1 && moved[tap+1]==-.5f && moved[2*tap]==.5f);
    ordered.find(b)->power(false);
    CHECK(swapAt50ms(old,ordered)==moved);

    FxBus single;
    const auto key=single.append(echo);
    auto duplicate=single;
    const auto clone=duplicate.duplicate(key);
    duplicate.get<Delay>(clone).dry=100;
    auto copied=swapAt50ms(single,duplicate);
    CHECK(copied[tap]==1 && copied[2*tap]==1.5f);
    CHECK(single.get<Delay>(key).dry==0 && duplicate.get<Delay>(key).dry==0);
    auto fresh=single;
    CHECK(fresh.remove(key));
    CHECK(fresh.append(echo)!=key);
    CHECK(swapAt50ms(single,fresh)[tap]==0);
    auto muted=single;
    muted.find(key)->mix=0;
    auto wet=swapAt50ms(muted,single);
    CHECK(wet[0]==1 && wet[tap]==1 && wet[tap*2]==.5f);
    muted.find(key)->power(false);
    auto bypass=swapAt50ms(muted,single);
    CHECK(bypass[0]==1 && bypass[tap]==0 && bypass[tap*2]==0);
    auto turnOff=swapAt50ms(single,muted);
    CHECK(turnOff[tap]==0);
    std::cout << "A/B reorder at 50ms changes first return 200 -> 100ms; no alias on duplication;\n"
                 "Mix 0 preserves tails; bypass, new IDs, explicit reset clear them\n";
}
