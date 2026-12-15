// SPDX-License-Identifier: GPL-3.0-only
#include "sound.hpp"
#include "project.hpp"
#include "src/devices/tests/check.hpp"
#include "src/devices/tests/watch_heap.hpp"
#include <QCoreApplication>
#include <iostream>

using namespace ayaori;
namespace {
void clipPreview(){
    auto s=Song::blank();
    s.activate(0);
    auto src=std::make_shared<Sample>();src->rate=44100;src->channels=2;
    for(int i=0;i<44100;i++){
        auto v=int16_t(std::lround(12000.*std::sin((2.*3.141592653589793*220./44100)*i)));
        src->pcm.push_back(v);src->pcm.push_back(-v);
    }
    const int first=4*PPQ,end=first+2*PPQ;
    s.automation.push_back({s.nextId++,Tempo,{{first,150,false},{end,115,true}},first,end,-1});
    s.tracks[0].gain=100;
    s.tracks[0].sample={src,60,318,42041,AudioRegion{first,AudioMode::Stretch,505,AudioFit::Beats,2*PPQ}};
    const auto plan=compile(s);
    const int at=plan.clock.frame(first),n=plan.clock.frame(end)-at;
    std::vector<float> expected(2*n),actual(2*n);
    render(plan,at,n,expected.data());
    CHECK(std::any_of(expected.begin(),expected.end(),[](float v){return std::abs(v)>.2f;}));
    auto owner=std::make_unique<ui::Sound>(true);
    auto& output=*owner;
    output.publish(compile(s));output.seek(247);
    const auto pull=[&](float* p,int frames){
        watching=true;output.pull(p,frames);watching=false;
        CHECK(!allocations && !frees && output.position()==247 && !output.playing());
    };
    for(bool repeat:{true,false}){
        CHECK(output.previewClip(plan.audio[0],repeat));
        for(int pass=0;pass<(repeat?3:1);++pass){
            for(int offset=0;offset<n;offset+=257)pull(actual.data()+2*offset,std::min(257,n-offset));
            CHECK(actual==expected && output.previewing()==repeat);
        }
        if(repeat){
            pull(actual.data(),n-3);pull(actual.data(),8);
            CHECK(std::equal(actual.begin(),actual.begin()+6,expected.end()-6));
            CHECK(std::equal(actual.begin()+6,actual.begin()+16,expected.begin()));
        }
        output.stopPreview();pull(actual.data(),1024);
        CHECK(std::all_of(actual.begin(),actual.begin()+2048,[](float x){return x==0;}));
    }
    std::cout<<"Clip audition: three loops, split wrap, one-shot, independent cursor, Stop and heap guard OK\n";
}
void metronomeTest(){
    auto song=Song::blank(100);
    constexpr int end=8*PPQ;
    song.minimumTicks=end;
    CHECK(song.meter.set({9*Step,3,8}));
    CHECK(song.meter.set({23*Step,2,16}));
    song.automation.push_back({song.nextId++,Tempo,{{0,100,false},{4*PPQ,180,false},{end,84,false}},0,end});
    CHECK(song.valid());
    const auto clock=timeline(song,Rate);
    auto owner=std::make_unique<ui::Sound>(true);
    auto& output=*owner;
    output.publish(compile(song),song.meter);
    output.monitor.focus=devices::Master;
    output.loop(false);
    CHECK(!output.metronome() && output.start());
    std::array<float,1024> scratch{};
    const auto read=[&](float* ptr,int count){
        watching=true;output.pull(ptr,count);watching=false;
        CHECK(!allocations && !frees);
    };
    const auto silence=[](const float* a,int samples){
        return std::all_of(a,a+samples,[](float n){return n==0;});
    };
    read(scratch.data(),512);CHECK(silence(scratch.data(),1024));
    output.seek(0);
    output.metronome(true);
    // Compare the entire variable-tempo song against independently
    // enumerated beat offsets. The 3/8 change intentionally cuts a bar.
    const std::array beats{0,4,8,9,11,13,15,17,19,21,23,24,25,26,27,28,29,30,31};
    const std::array barHeads{0,9,15,21,23,25,27,29,31};
    std::vector<float> check(clock.frame(end)*2);
    int packets=0;
    for(int at=0,iteration=0;at<clock.frame(end);iteration++){
        constexpr int pattern[]={1,197,512,379,11,251};
        const int n=std::min(pattern[iteration%6],clock.frame(end)-at);
        if(iteration==360)output.publish(compile(song)); // fader preview retains meter
        read(check.data()+at*2,n);
        output.monitor.drain([&](const ui::Monitor::Packet& packet){
            CHECK(packet.bus==devices::Master && silence(packet.samples,packet.frames*2));++packets;
        });
        at+=n;
        CHECK(output.position()==at);
        output.collect();
    }
    CHECK(!output.playing() && packets>500);
    CHECK(output.monitor.peak[devices::Master*2].load()==0);
    std::vector<float> expected(check.size());
    const auto shape=[&](int tick){
        auto it=check.begin()+2*clock.frame(tick);
        return std::vector<float>(it,it+2*Rate/50);
    };
    const auto accent=shape(0),normal=shape(PPQ);
    CHECK(accent[0]!=0 && normal[0]!=0 && accent!=normal);
    CHECK(*std::max_element(accent.begin(),accent.end())>*std::max_element(normal.begin(),normal.end()));
    for(auto at:beats){
        const auto& click=std::find(barHeads.begin(),barHeads.end(),at)!=barHeads.end()?accent:normal;
        std::copy(click.begin(),click.end(),expected.begin()+2*clock.frame(at*Step));
    }
    CHECK(expected==check);
    for(size_t i=0;i<check.size();i+=2)CHECK(check[i]==check[i+1]);
    // Start just before the loop wraps in the middle of a device buffer.
    song.cycle={9*Step,23*Step};
    output.publish(compile(song),song.meter);
    output.loop(true);output.seek(clock.frame(23*Step)-73);CHECK(output.start());
    read(scratch.data(),512);CHECK(silence(scratch.data(),146));
    CHECK(std::equal(scratch.begin()+146,scratch.end(),accent.begin()));
    CHECK(output.position()==clock.frame(9*Step)+439);
    output.pause();read(scratch.data(),127);CHECK(silence(scratch.data(),254));
    CHECK(output.start());read(scratch.data(),127);
    CHECK(std::equal(scratch.begin(),scratch.begin()+254,accent.begin()+878));
    output.seek(clock.frame(11*Step));read(scratch.data(),100);
    CHECK(std::equal(scratch.begin(),scratch.begin()+200,normal.begin()));
    output.metronome(false);read(scratch.data(),200);CHECK(silence(scratch.data(),400));
    output.stop();output.metronome(true);read(scratch.data(),512);CHECK(silence(scratch.data(),1024));
    std::cout<<"Monitor click: 19 beats at exact frames, 4/4 to 3/8 to 2/16, tempo ramps, "
                "no Master leakage, variable buffers, loop, pause, stop and seek\n";
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    clipPreview();
    metronomeTest();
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
