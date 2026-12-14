// SPDX-License-Identifier: GPL-3.0-only
#include "timeline_view.hpp"
#include "../src/devices/tests/check.hpp"
#include <cstdio>

int main(){
    using namespace ayaori;
    constexpr int bound=8192*PPQ;
    for(int width:{143,350,574,1027,2160,8192}){
        ui::TimelineView v(bound);
        CHECK(!v.first && v.end()==SongTicks);
        CHECK(!v.followStart(-1,500) && !v.followStart(4*PPQ,0));
        CHECK(v.followStart(v.length*2/5+1,0)==1);
        v.position(16*PPQ);
        CHECK(v.followStart(-1,10)==16*PPQ);
        CHECK(v.followStart(17*PPQ,16*PPQ)==16*PPQ);
        CHECK(v.followStart(17*PPQ,18*PPQ)==17*PPQ-v.length*2/5);
        CHECK(v.followStart(0,16*PPQ)==0);
        CHECK(v.followStart(bound,16*PPQ)==bound-v.length);
        for(int bar:{1,8,9,32,129,513,2048}){
            v.reset();
            v.position((bar-1)*4*PPQ);
            CHECK(v.first==(std::min(bar,2041)-1)*4*PPQ);
            for(int step=v.first;step<=v.end();step+=Step){
                const int x=v.pixel(step,width);
                CHECK(x>=0 && x<=width && v.tick(x,width)==step);
            }
            v.extend(0);const int remembered=v.extent;
            v.extend(bound,true);CHECK(v.extent==remembered);
            v.extend(bound);CHECK(v.extent==bound);
            for(int x:{0,width/7,width/2,width}){
                const int origin=v.tick(x,width,1);
                v.zoom(x,width,true);
                CHECK(std::abs(origin-v.tick(x,width,1))<=Step/2+1);
                v.zoom(x,width,false);
                CHECK(v.first>=0 && v.end()<=bound);
            }
        }
        v.fit(129*4*PPQ);CHECK(v.first==0 && v.end()==129*4*PPQ);
        for(int i=0;i<20;++i)v.zoom(width/2,width,false);
        CHECK(v.end()==bound && v.first==0 && v.extent==bound);
        for(int i=0;i<20;++i)v.zoom(width/2,width,true);
        CHECK(v.length==16*Step && v.first%Step==0);
        v.position(bound);CHECK(v.end()==bound);
        CHECK(v.tick(-1,width)==v.first && v.tick(width+1,width)==bound);
        v.position(-Step);CHECK(v.first==0);
    }
    std::puts("Timeline: six widths, seven bar addresses, anchored zoom, drag headroom and both limits");
}
