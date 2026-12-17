// SPDX-License-Identifier: GPL-3.0-only
#include "live_ring.hpp"
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace ayaori::keys;
using ui::LiveRing;
static void check(bool result) { if(!result)std::abort(); }
static auto unity=[](int t) noexcept { check(t==2);return LiveRing::Gains{1,1}; };

int main() {
    LiveRing ring;
    ring.observeRequest(128);check(ring.minimumDepth()==3);
    ring.observeRequest(2048);check(ring.minimumDepth()==10);
    ring.observeRequest(64);check(ring.minimumDepth()==10);
    ring.resetPeriod();check(ring.minimumDepth()==2);
    Packet p;
    std::array<float,1024> dest;
    dest.fill(.25f);
    check(ring.mix(dest.data(),512,unity)==0 && dest.back()==.25f);
    ring.allow(1);
    p.stereo.fill(.5f);
    for(unsigned i=0;i<LiveRing::Capacity;++i)check(ring.push(1,2,p));
    check(!ring.push(1,2,p) && ring.queued()==LiveRing::Capacity);
    check(ring.mix(dest.data(),17,unity)==17);
    check(dest[33]==.75f && dest[34]==.25f && !ring.push(1,2,p));
    ring.allow(0);
    check(ring.mix(dest.data()+34,16,unity)==0 && !ring.queued() && dest[34]==.25f);
    check(ring.push(1,2,p)); // old reply races a new session
    ring.allow(2);
    p.stereo.fill(-.25f);
    check(ring.push(2,2,p));
    check(ring.mix(dest.data()+34,511-17,[](int){return LiveRing::Gains{1,0};})==256);
    check(dest[34]==0 && dest[35]==.25f && dest[34+512]==.25f);

    // A late reply is stale even if its sequence and session still match.
    const auto issued=ring.clock();
    ring.expect(2);
    dest.fill(.25f);
    check(ring.mix(dest.data(),512,unity)==0 && ring.misses()==1);
    check(ring.push(2,2,p,issued,256));
    check(ring.mix(dest.data(),32,unity)==0 && ring.expired()==1 && dest.front()==.25f);
    ring.expect(0);
    constexpr int count=20000;
    std::jthread producer([&]{
        Packet block;
        for(int i=0;i<count;++i) {
            for(int j=0;j<Frames;++j) {
                block.stereo[2*j]=float(i*Frames+j+1);
                block.stereo[2*j+1]=-block.stereo[2*j];
            }
            while(!ring.push(2,2,block))std::this_thread::yield();
        }
    });
    int total=0;
    for(int iteration=0;total<count*Frames;++iteration) {
        dest.fill(0);
        const int n=ring.mix(dest.data(),1+(iteration*97)%512,unity);
        for(int i=0;i<n;++i) {
            check(dest[2*i]==float(total+i+1) && dest[2*i+1]==-dest[2*i]);
        }
        if(!n)std::this_thread::yield();
        total+=n;
    }
    std::puts("SPSC: partial revoke, old session, overrun, underrun and 5120000 stereo frames passed");
}
