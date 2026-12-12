// SPDX-License-Identifier: GPL-3.0-only
#include "sound.hpp"
#include "project.hpp"
#include "src/devices/tests/check.hpp"
#include "src/devices/tests/watch_heap.hpp"
#include <QCoreApplication>
#include <iostream>

using namespace ayaori;
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    auto song=readSong("rack-v6.ayaori");
    CHECK(song.rack.bus[1].count==10);
    ui::Sound sound(true);
    sound.monitor.focus=1;
    sound.loop(false);
    sound.publish(compile(song));
    CHECK(sound.start());
    devices::Stream reference(song);
    std::array<float,1024> actual{},expected{},bass{};
    int pulls=0;
    auto read=[&](int n){
        watching=true;
        sound.pull(actual.data(),n);
        watching=false;
        ++pulls;
        CHECK(!allocations && !frees);
    };
    int refreshed=0;
    for(int i=0;i<420;++i){
        int n=(i%2)?509:128;
        int pos=sound.position();
        if(i==235){
            sound.pause();
            read(n);
            CHECK(!sound.playing() && sound.position()==pos &&
                  std::all_of(actual.begin(),actual.begin()+2*n,[](float x){return x==0;}));
            CHECK(sound.start());
        }
        // Replacing an identical plan must not cut any of the ten tails.
        if(i%50==0){sound.publish(compile(song));++refreshed;}
        read(n);
        reference.player.render(reference.plan,pos,n,expected.data(),false,{nullptr,bass.data(),nullptr});
        CHECK(std::equal(actual.begin(),actual.begin()+2*n,expected.begin()));
        CHECK(sound.position()==pos+n);
        bool seen=false;
        sound.monitor.drain([&](const ui::Monitor::Packet& p){
            CHECK(p.frames==n && p.bus==1 && std::equal(p.samples,p.samples+2*n,bass.begin()));
            seen=true;
        });
        CHECK(seen);
        const auto m=sound.meters();
        CHECK(m.bus[1].find(8) && m.bus[1].find(8)->left==reference.player.meters().bus[1].find(8)->left);
        sound.collect();
    }
    sound.seek(reference.plan.frames-31);
    read(512);
    CHECK(sound.position()==reference.plan.frames && !sound.playing());
    CHECK(std::all_of(actual.begin()+62,actual.end(),[](float f){return f==0;}));
    sound.loop(true);
    sound.seek(reference.plan.frames-31);CHECK(sound.start());
    read(512);
    CHECK(sound.position()==481 && sound.playing());
    sound.stop();
    CHECK(sound.audition(song,2,63,105));
    read(512);
    devices::Cue cue(song,2,63,105);
    CHECK(std::equal(actual.begin(),actual.end(),cue.audio.begin()));
    CHECK(std::any_of(actual.begin(),actual.end(),[](float f){return f!=0;}));
    sound.stop();
    read(512);
    CHECK(sound.position()==0 && std::all_of(actual.begin(),actual.end(),[](float f){return f==0;}));
    std::cout << pulls << " Studio audio pulls, " << refreshed
              << " plan refreshes, matching wet taps and insert meters, pause/loop/stop + SF2 cue; "
              << allocations << " allocations, " << frees << " frees in pull\n";
}
