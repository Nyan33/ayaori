// SPDX-License-Identifier: GPL-3.0-only
#include "../transport.hpp"
#include "../studies.hpp"
#include "check.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

int main() {
    for (int rate : {44100,48000}) {
        auto song=studies();
        CHECK(song.create(Tempo));
        song.automation.back().keys.back().value=164;
        auto& melody=song.tracks[2].clips[0].notes.front();
        melody.slides={{0,Step,melody.pitch+3,19,-64,51}};
        Transport out(rate);
        out.publish(song);
        out.play();
        Stream expected(song,rate);
        std::array<float,1024> a{},b{};
        int pos = 0;
        for (int i=0;i<800;++i) {
            // Replace the stream with a copy as if an unrelated control had
            // moved. Compatible echo/reverb memories must be sample-exact.
            if (i%43==0) {
                auto inaudible=song;
                inaudible.rack.bus[0].add(Delay{}).wet=50; // disabled
                out.publish(inaudible);
                out.publish(song); // queued revision is coalesced, not played
            }
            const int frames=1+int(i*19%512);
            expected.render(pos,frames,a.data());
            out.render(b.data(),frames);
            pos += frames;
            CHECK(std::equal(a.begin(),a.begin()+frames*2,b.begin()));
            CHECK(out.tick()==expected.plan.clock.tick(pos));
            if (i%200==199) CHECK(out.meters().bus[Master].left>0);
            out.collect();
        }
        const int to=Step*4;
        out.jump(to);
        out.render(a.data(),512);
        expected.render(expected.plan.clock.frame(to),512,b.data());
        CHECK(a==b);
        out.pause();
        const int frozen=out.tick();
        out.render(a.data(),512);
        CHECK(!out.playing() && out.tick()==frozen);
        CHECK(std::all_of(a.begin(),a.end(),[](float v){return v==0;}));
        out.play();
        out.render(a.data(),512);
        expected.render(expected.plan.clock.frame(to)+512,512,b.data());
        CHECK(a==b);
        CHECK(out.loops());
        out.setLoop(false);
        out.jump(SongTicks-1);
        out.render(a.data(),512);
        expected.render(expected.plan.clock.frame(SongTicks-1),512,b.data());
        CHECK(a==b && !out.loops() && !out.playing() && out.tick()==SongTicks);
        out.play();
        out.render(a.data(),512);
        expected.render(0,512,b.data());
        CHECK(a==b);
        out.stop();
        out.render(a.data(),512);
        CHECK(!out.playing() && out.tick()==0);
        CHECK(std::all_of(a.begin(),a.end(),[](float v){return v==0;}));
        out.hit(song,2,60,100);
        out.hit(song,2,69,100);
        Cue note(song,2,69,100,rate);
        out.render(a.data(),512);
        CHECK(std::equal(a.begin(),a.end(),note.audio.begin()));
        for (int i=0;i<25;++i) out.render(a.data(),512);
        CHECK(std::all_of(a.begin(),a.end(),[](float v){return v==0;}));
        std::cout << rate << " Hz: contiguous " << pos
                  << " frames, 19 revisions with tails intact, seek/stop, latest cue only\n";
    }
}
