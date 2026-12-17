// SPDX-License-Identifier: GPL-3.0-only
// Explicit, pinned test instrument only. No plugin discovery or physical device.
#include "ay_runtime.hpp"
#include "sound.hpp"
#include "src/devices/tests/check.hpp"
#include "src/devices/tests/watch_heap.hpp"
#include <QCoreApplication>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace ayaori;
namespace n=ui::native;

int main(int argc,char** argv)try{
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    CHECK(args.size()==4);
    auto program=std::make_shared<n::Program>(n::inspect(args[1],args[2],args[3]));
    sdk::Instance init(*program->module,Rate);
    auto binding=std::make_shared<const AyBinding>(program->binding(init.save()));
    Song song=Song::blank();
    CHECK(song.activate(0));song.master=100;
    song.tracks[0].ay.binding=binding;song.tracks[0].gain=100;
    ui::Sound sound(true,true);
    sound.publish(compile(song));
    auto& live=sound.ayKeys;
    auto prepare=[&]{live.prepare(0,program,binding,{});};
    std::array<float,2048> stereo{};
    auto pull=[&](int count){
        watching=true;sound.pull(stereo.data(),count);watching=false;
        CHECK(!allocations && !frees);
        float peak=0;
        for(int i=0;i<2*count;++i){CHECK(std::isfinite(stereo[i]));peak=std::max(peak,std::abs(stereo[i]));}
        return peak;
    };
    prepare();
    CHECK(!pull(128));
    for(int count:{64,128,256,511}){
        sound.stopPreview();prepare();
        CHECK(live.note(1,60,.75f,-1,false));
        CHECK(pull(count)>0); // no event pump, no look-ahead
        CHECK(live.note(2,67,.8f,-1,false));
        CHECK(live.release(1));
        CHECK(pull(count)>0 && live.active());
        CHECK(live.release(1)); // duplicate release must not cut G
        CHECK(pull(count)>0 && live.active());
        CHECK(live.note(2,67,.7f,-1,false)); // reattack while held
        CHECK(pull(count)>0);
        for(int i=0;i<128;++i)pull(256);
        CHECK(live.active()); // still held beyond old fixed 600 ms limit
        CHECK(live.release(2) && !live.active());
        for(int i=0;i<40;++i)pull(256);
        CHECK(!pull(256));
        CHECK(live.note(3,62,.7f,-1,false) && live.release(3));
        CHECK(pull(256)>0); // sub-period tap
        CHECK(!sound.position() && !sound.playing());
        sound.stop();CHECK(!pull(count));
    }
    prepare();CHECK(live.note(0,60,.8f,binding->firstKey,true));
    for(int n=0;n<Rate*3/5;){
        int frames=std::min(173,Rate*3/5-n);
        const float peak=pull(frames);
        if(!n)CHECK(peak>0);
        n+=frames;
    }
    CHECK(!pull(128) && !live.active());
    CHECK(live.note(1,60,.75f,-1,false));
    std::array<char,256*8> pcm{};
    CHECK(sound.read(pcm.data(),pcm.size())==int(pcm.size()));
    CHECK(std::any_of(pcm.begin(),pcm.end(),[](char x){return x!=0;}));
    sound.stop();CHECK(!pull(256));
    prepare();
    for(int i=0;i<64;++i)CHECK(live.note(0,60,.6f,-1,true));
    CHECK(!live.note(0,61,.6f,-1,true)); // bounded overflow revokes the stream
    CHECK(!live.active() && !pull(256));
    prepare();
    song.tracks[0].mute=true;sound.publish(compile(song));
    CHECK(live.note(4,67,.7f,-1,false));CHECK(!pull(256));
    song.tracks[0].mute=false;song.rack.routing.groups.front()={"Bus",50};
    CHECK(song.rack.routing.connect(0,devices::FirstBus,true));
    sound.publish(compile(song));CHECK(pull(256)>0);
    CHECK(song.rack.routing.connect(devices::FirstBus,devices::Master));
    sound.publish(compile(song));CHECK(!pull(256));
    sound.stopPreview();song.rack.routing={};sound.publish(compile(song));
    // Exercise patch retirement against an actual concurrent pull thread.
    std::atomic<unsigned> pulls{};
    {
        std::jthread audio([&](std::stop_token stop){
            while(!stop.stop_requested()){
                watching=true;sound.pull(stereo.data(),256);watching=false;
                if(allocations || frees)std::abort();
                ++pulls;
            }
        });
        while(!pulls.load())std::this_thread::yield();
        for(int i=0;i<100;++i){
            prepare();CHECK(live.note(1,60+i%12,.8f,-1,false));
            if(i%2)std::this_thread::yield();
            live.stop();live.collect();
        }
    }
    CHECK(!pull(256));live.collect();
    std::printf("AYPLUG live %s: first pull 64/128/256/511, chords, retrigger, quick release, held, "
                "Stop, mute, disconnect, overflow, retirement (%u concurrent pulls); no host heap in pulls.\n",
                argv[2],pulls.load());
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
