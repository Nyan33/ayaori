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
    ui::AudioLoad measured;
    CHECK(!measured.read(0).active);
    measured.submit(1000,5'001'000,480,48000);
    auto first=measured.read(5'001'000);
    CHECK(first.active && first.average==50. && first.peak==50. && !first.late);
    measured.submit(10'000'000,22'000'000,441,44100);
    auto hot=measured.read(22'000'001);
    CHECK(hot.average>51. && hot.average<52. && hot.peak==120. && hot.late==1);
    CHECK(!measured.read(600'000'000).active);
    measured.submit(720'000'000,730'000'000,441,44100);
    auto recovered=measured.read(730'000'001);
    CHECK(recovered.active && recovered.average==100. && recovered.peak==100. && !recovered.late);
    measured.idle();CHECK(!measured.read(730'000'002).active);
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
    // Auditioning the sixteenth instrument must not route to the legacy
    // master index (3) or silently fall back to track zero.
    constexpr int last=MaxTracks-1;
    CHECK(song.activate(last));
    song.tracks[last].generator=1;
    CHECK(sound.audition(song,last,45,113));
    read(512);
    devices::Cue high(song,last,45,113);
    CHECK(std::equal(actual.begin(),actual.end(),high.audio.begin()));
    CHECK(std::any_of(actual.begin(),actual.end(),[](float f){return f!=0;}));
    sound.stop();
    CHECK(!sound.audioLoad().active);
    // Exercise the real readData path and both sub-frame and multi-chunk reads.
    std::array<char,4096> bytes{};
    CHECK(sound.read(bytes.data(),bytes.size())==int(bytes.size()));
    CHECK(!sound.audioLoad().active);
    CHECK(sound.start());
    watching=true;
    const auto bytesRead=sound.read(bytes.data(),4093);
    watching=false;
    CHECK(bytesRead==4093 && !allocations && !frees);
    auto current=sound.audioLoad();
    CHECK(current.active && current.average>0. && current.peak>=current.average);
    CHECK(sound.read(bytes.data(),3)==3 && sound.audioLoad().average==current.average);
    std::cout<<"Audio budget: average "<<current.average<<"%, peak "<<current.peak
             <<"%, "<<current.late<<" over budget; 1024 frames at 48000 Hz, 10 delays, no audio hardware\n";
    sound.stop();
    CHECK(sound.read(bytes.data(),128)==128 && !sound.audioLoad().active);
    std::cout << pulls << " Studio audio pulls, " << refreshed
              << " plan refreshes, matching wet taps and insert meters, pause/loop/stop + SF2 cue; "
              << allocations << " allocations, " << frees << " frees in pull\n";
}
