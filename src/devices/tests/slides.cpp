// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../factory_bank.hpp"
#include "../player.hpp"
#include "../studies.hpp"
#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;

static double hz(const std::vector<float>& audio, int begin, int end, int rate, int ch = 0) {
    double first = 0, last = 0;
    int count = 0;
    for (int i=begin; i<end; ++i) {
        const double a = audio[2*i+ch], b = audio[2*i+2+ch];
        if (a <= 0 && b > 0) {
            last = i - a / (b - a);
            if (!count++) first = last;
        }
    }
    CHECK(count > 10);
    return rate * (count - 1.) / (last - first);
}

static std::vector<float> play(const Song& s, int rate) {
    Stream stream(s,rate);
    std::vector<float> x(4*rate), split(x.size());
    stream.render(0,rate*2,x.data());
    for (int pos=0; pos<rate*2;) {
        const int count = std::min(rate*2-pos, pos%481 + 1);
        stream.render(pos,count,split.data()+pos*2);
        pos += count;
    }
    CHECK(x == split);
    stream.render(rate*3/4,721,split.data());
    CHECK(std::equal(split.begin(),split.begin()+1442,x.begin()+2*(rate*3/4)));
    return x;
}

// Isolate the fundamental: the Lead deliberately has a detuned second
// harmonic (2.002x) which moves the raw zero crossings during a held note.
static double fundamental(const std::vector<float>& audio, int begin, int end, int rate, int ch = 0) {
    const auto coarse = hz(audio,begin,end,rate,ch);
    const auto power = [&](double f) {
        double real = 0, imag = 0;
        for (int i=begin; i<end; ++i) {
            double phase = 2*std::numbers::pi*(i-begin);
            double sample = audio[i*2+ch]*(1-std::cos(phase/(end-begin-1)));
            real += sample*std::cos(phase*f/rate);
            imag += sample*std::sin(phase*f/rate);
        }
        return real*real + imag*imag;
    };
    double lo = coarse-3, hi = coarse+3;
    for (int i=0;i<17;++i) {
        double a=std::lerp(lo,hi,1./3), b=std::lerp(lo,hi,2./3);
        if (power(a)>power(b)) hi=b; else lo=a;
    }
    return (lo+hi)/2;
}

static double rms(const std::vector<float>& x, int rate, int ms0, int ms1, int ch) {
    const int first = rate * ms0/1000, last = rate * ms1/1000;
    double sum = 0;
    for (int i=first;i<last;i++) sum += double(x[2*i+ch])*x[2*i+ch];
    return std::sqrt(sum/(last-first));
}

static void expression(int rate, int track) {
    Song s;
    if (!track) s.rack.instruments[0] = {true,SoundFont::parse(factoryBank())};
    const auto caps = slideCapabilities(s,track);
    CHECK(caps.pitch && caps.fine && caps.pan && caps.volume);
    auto& notes = s.tracks[track].clips[0].notes;
    notes.push_back({s.nextId++,0,PPQ*4,57,100,
                     {{2*Step,4*Step,69,50,100,25}, {8*Step,2*Step,-1,{},0,{}},
                      {12*Step,2*Step,57}, {14*Step,Step,-1,{},{},0}},-25,-80});
    CHECK(s.valid());
    const auto solo = play(s,rate);
    const double a = fundamental(solo,rate/16,rate/5,rate);
    const double b = fundamental(solo,rate*8/10,rate*9/10,rate,1);
    const double c = fundamental(solo,rate*13/10,rate*14/10,rate);
    const double d = fundamental(solo,rate*176/100,rate*186/100,rate);
    CHECK(std::abs(a-220*std::exp2(-25./1200))<.3);
    CHECK(std::abs(b-440*std::exp2(50./1200))<.3);
    CHECK(std::abs(b-c)<.3 && std::abs(d-b/2)<.3);
    const auto p = compile(s,rate);
    CHECK(p.events.size() == 2);
    const auto& g = *p.tones.front().glide;
    auto first = g.position(rate/2).expression;
    CHECK(std::abs(first.pan-.1)<1e-5 && std::abs(first.volume-.625)<1e-5);
    auto last = g.position(rate*2).expression;
    CHECK(last.pan==0 && last.volume==0);
    // Compare against a separately rendered, unpanned carrier with the same
    // pitch trajectory. This checks gain after the synth or SF2 envelope.
    Song neutral = s;
    auto& ref = neutral.tracks[track].clips[0].notes.front();
    ref.pan = 0;
    ref.slides = {{2*Step,4*Step,69,50}, {12*Step,2*Step,57}};
    const auto dry = play(neutral,rate);
    CHECK(rms(solo,rate,800,990,0)==0 && rms(solo,rate,800,990,1)>1.e-5);
    CHECK(rms(solo,rate,1900,1990,0)==0 && rms(solo,rate,1900,1990,1)==0);
    double maxError = 0;
    for (int channel : {0,1}) {
        const double ratio = rms(solo,rate,1300,1450,channel)/rms(dry,rate,1300,1450,channel);
        CHECK(std::abs(ratio-.25)<1e-5);
        // Seek right to the middle of both an in-progress ramp and its hold.
        Stream jumped(s,rate);
        std::array<float,514> block;
        for (int start : {rate*13/10,rate/2,rate*17/10,rate/10,rate*19/10}) {
            jumped.render(start,257,block.data());
            for (int i=0;i<257;++i) CHECK(block[2*i+channel]==solo[2*(start+i)+channel]);
        }
    }
    notes.push_back({s.nextId++,0,4*PPQ,64,100,{},-11,60});
    Song heldOnly = s;
    heldOnly.tracks[track].clips[0].notes.erase(heldOnly.tracks[track].clips[0].notes.begin());
    const auto held = play(heldOnly,rate);
    const auto both = play(s,rate);
    for (size_t i=0; i<both.size(); ++i)
        maxError = std::max(maxError,std::abs(double(both[i])-held[i]-solo[i]));
    CHECK(maxError < 1.e-6);
    CHECK(std::abs(hz(held,rate/10,rate*14/10,rate,1)-329.628*std::exp2(-11./1200))<.3);
    auto data = encode(s);
    CHECK(decode(data) == s && data.find("null,null,0,null")!=std::string::npos);
    History history;
    history.song = s;
    history.song.tracks[track].clips[0].notes.front().slides[1].pan = -65;
    CHECK(history.commit(s) && history.undo() && history.song == s && history.redo());
    std::cout << rate << " Hz source " << track << ": detune " << a << " -> " << b
              << " -> " << d << " Hz, full right then 0.25 L/R then silence, held delta "
              << maxError << "\n";
    auto& mod = notes.front().slides[1];
    mod.pan.reset(); CHECK(!s.valid()); // An entirely empty slide is not a note.
    mod.pan = -101; CHECK(!s.valid()); mod.pan = 0;
    mod.volume = 128; CHECK(!s.valid()); mod.volume = 0;
    mod.fine = 1201; CHECK(!s.valid()); mod.fine = 0;
    CHECK(s.valid() && decode(encode(s))==s);
}

// Optional listening example. The held harmony does not follow the gliding lead.
static Song phrase() {
    auto s = studies();
    s.tracks[0].gain = 48;
    s.tracks[1].gain = 54;
    s.tracks[2].gain = 85;
    std::erase_if(s.tracks[0].clips[0].notes,[](auto& n){ return n.tick < PPQ*8; });
    std::erase_if(s.tracks[1].clips[0].notes,[](auto& n){ return n.tick < PPQ*8; });
    const int keys[]{57,60,63,61,65,68,67,65};
    for (int clip=0; clip<2; ++clip) {
        auto& melody = s.tracks[2].clips[clip].notes;
        melody.clear();
        for (int i=0; i<4; ++i) {
            const int tick = PPQ*4*i;
            const int root = keys[clip*4+i];
            melody.push_back({s.nextId++,tick,PPQ*4,root,115,
                {{PPQ, i % 2 ? Step*2 : PPQ, root+(i % 2 ? 7 : 12)},
                 {PPQ*3,Step*2,root+(i<2 ? 0 : 3)}}});
            auto& first = melody.back().slides.front();
            first.fine = i%2 ? 18 : -16;
            first.pan = i%2 ? -80 : 80;
            first.volume = 76;
            melody.back().pan = -*first.pan;
            melody.back().slides.back().fine = 0;
            melody.back().slides.back().pan = 0;
            melody.back().slides.back().volume = 112;
            melody.push_back({s.nextId++,tick,PPQ*4,root-5,57});
        }
    }
    return s;
}
int main(int argc, char** argv) {
    Song empty;
    CHECK(!supportsSlides(empty,-1) && !supportsSlides(empty,3) && !supportsSlides(empty,0));
    CHECK(supportsSlides(empty,1) && supportsSlides(empty,2));
    empty.tracks[0].clips[0].notes.push_back({empty.nextId++,0,PPQ,36,95,{{0,Step,48}}});
    CHECK(!empty.valid());
    const auto drums = slideCapabilities(empty,0);
    CHECK(!drums.pitch && !drums.fine && !drums.pan && !drums.volume);
    auto gesture = empty;
    gesture.tracks[0].clips[0].notes.front().slides = {{0,Step,-1,{},0,0}};
    CHECK(!gesture.valid());
    reject([&]{compile(empty);});
    for (int rate : {44100,48000}) for (int t : {0,1,2}) {
        expression(rate,t);
        Song s;
        if (!t) s.rack.instruments[0] = {true,SoundFont::parse(factoryBank())};
        CHECK(supportsSlides(s,t));
        auto& notes = s.tracks[t].clips[0].notes;
        notes.push_back({s.nextId++,0,PPQ*4,57,110,{{PPQ,PPQ,69},{PPQ*3,PPQ/2,57}}});
        auto solo = play(s,rate);
        const double start = fundamental(solo,rate/10,rate*4/10,rate);
        const double middle = hz(solo,rate*70/100,rate*80/100,rate);
        const double end = hz(solo,rate*11/10,rate*14/10,rate);
        const double down = hz(solo,rate*18/10,rate*19/10,rate);
        CHECK(std::abs(start-220) < .2 && std::abs(middle-311.13) < 1.5);
        CHECK(std::abs(end-440) < .2 && std::abs(down-220) < .2);
        notes.push_back({s.nextId++,0,PPQ*4,64,100});
        CHECK(compile(s,rate).events.size() == 4);
        auto both = play(s,rate);
        auto heldOnly = s;
        heldOnly.tracks[t].clips[0].notes.erase(heldOnly.tracks[t].clips[0].notes.begin());
        auto other = play(heldOnly,rate);
        double error = 0;
        for (size_t i=0; i<solo.size(); ++i)
            error = std::max(error,std::abs(double(both[i]) - solo[i] - other[i]));
        CHECK(error < 1e-6);
        CHECK(std::abs(hz(other,rate*6/10,rate*12/10,rate)-329.63) < .3);
        s.duplicate(t,0);
        auto copy = decode(encode(s));
        CHECK(copy == s && copy.tracks[t].clips[1].notes.front().slides == notes.front().slides);
        CHECK(s.create(Tempo));
        s.automation.back().keys.back().value = 171;
        const auto plan = compile(s,rate);
        const auto& segments = plan.tones[0].glide->segments;
        CHECK(segments.front().first == plan.clock.frame(PPQ));
        CHECK(segments.back().end == plan.clock.frame(PPQ*3+Step*2));
        for (size_t i=1; i<segments.size(); ++i) {
            auto& prev = segments[i-1];
            auto& now = segments[i];
            CHECK(std::abs(prev.at(now.first)-now.phase) < 1e-7);
        }
        auto& g = notes.front().slides;
        g[1].offset = Step;
        CHECK(!s.valid());
        g[1].offset = PPQ*4;
        CHECK(!s.valid());
        std::cout << rate << " Hz source " << t << ": " << start << " -> " << middle << " -> "
                  << end << " -> " << down << " Hz, held E4 differential " << error << '\n';
    }
    if (argc > 1) {
        const auto dir = std::filesystem::path(argv[1]);
        auto s = phrase();
        saveSong(s, dir/"Ayaori-Expression.ayaori");
        auto restored = readSong(dir/"Ayaori-Expression.ayaori");
        CHECK(s == restored);
        writeWav(compile(restored),dir/"Ayaori-Expression.wav");
    }
}
