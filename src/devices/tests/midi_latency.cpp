// SPDX-License-Identifier: GPL-3.0-only
#include "../../../project.hpp"
#include "../../../export.hpp"
#include "../transport.hpp"
#include "watch_heap.hpp"
#include "check.hpp"
#include <iostream>
#include <numbers>
#include <cmath>
#include <chrono>

using namespace ayaori;
using namespace ayaori::devices;

namespace {
Song source(int bpm=137) {
    auto s=Song::blank(bpm);
    s.minimumTicks=0;
    for(int t:{0,1,2}) {
        CHECK(s.activate(t));
        auto& row=s.tracks[t];
        row.generator=1;
        row.placements[0]={PPQ,PPQ};
        row.clips[0].notes.push_back({s.nextId++,0,PPQ,46+5*t,96});
    }
    return s;
}
int add(Song& s,int t,int mix=0,int port=1) {
    auto& bus=s.rack.bus[t];
    const int id=bus.append(Fx::Neptunia);
    CHECK(id);
    bus.find(id)->mix=mix;
    bus.get<Neptunia>(id).port=port;
    return id;
}
struct Capture {
    std::vector<float> main,a,b,c;
    explicit Capture(int n):main(2*n),a(2*n),b(2*n),c(2*n){}
    void run(Player& player,const Plan& plan,int pos,bool loop,int block) {
        const int frames=int(main.size()/2);
        for(int i=0;i<frames;i+=block) {
            const int count=std::min(block,frames-i);
            player.render(plan,pos,count,main.data()+2*i,loop,
                {a.data()+2*i,b.data()+2*i,c.data()+2*i});
            pos=loop?plan.range(true).wrap(pos+count):pos+count;
        }
    }
    bool operator==(const Capture&) const=default;
};
void compensation(int hz) {
    const auto src=source();
    auto with=src;
    add(with,0);add(with,0);add(with,1);add(with,Master);add(with,Master);
    const auto dry=compile(src,hz);
    const auto p=compile(with,hz);
    Player ref(dry),player(p);
    const int lag=4*neptuniaLatency(hz);
    CHECK(player.latencyFrames()==lag && !ref.latencyFrames());
    const int frames=dry.frames;
    Capture expected(frames),actual(frames);
    expected.run(ref,dry,0,false,179);
    CHECK(std::any_of(expected.a.end()-64,expected.a.end(),[](float f){return f!=0;}));
    actual.run(player,p,0,false,397);
    CHECK(expected==actual);
    // A seek close to the right edge must survive the final drain even
    // when the entire remaining excerpt is shorter than one insert.
    Capture tail(93);
    tail.run(player,p,frames-93,false,17);
    CHECK(std::equal(tail.main.begin(),tail.main.end(),expected.main.end()-186));
    CHECK(std::equal(tail.b.begin(),tail.b.end(),expected.b.end()-186));
    // Power removes latency. Mix zero still compensates a running path.
    for(auto& bus:with.rack.bus)
        for(int i=0;i<bus.count;++i)bus.entries[i].power(false);
    const auto bypass=compile(with,hz);
    Player off(bypass);
    CHECK(!off.latencyFrames());
    Capture through(frames);
    through.run(off,bypass,0,false,2048);
    CHECK(through==expected);
    std::cout<<hz<<" Hz: "<<lag<<" frames aligned across 3 lanes, 2 serial and 2 master inserts; last 93 frames intact\n";
}
void shortLoop() {
    auto s=source(200);
    s.cycle={Step,2*Step};
    const auto raw=compile(s,8000);
    for(int i=0;i<4;++i){add(s,0);add(s,Master);}
    auto p=compile(s,8000);
    Player ref(raw),fx(p);
    const auto loop=p.range(true);
    CHECK(loop.end-loop.first==600 && fx.latencyFrames()==1536);
    Capture a(11017),b(11017);
    a.run(ref,raw,loop.first,true,117);
    b.run(fx,p,loop.first,true,259);
    CHECK(a==b);
    std::cout<<"Startup longer than two loop passes: 18 wraps, no repeated gap or lost sample\n";
}
void transport() {
    auto s=source();
    add(s,0);add(s,Master);
    auto p=compile(s);
    Player reference(p),next(p),prior(p);
    const int warm=reference.latencyFrames(),size=warm+1749;
    Capture expected(size);
    expected.run(reference,p,0,false,256);
    int cold=0;
    std::array<float,398> audio{};
    Transport sink;
    sink.setLoop(false);
    sink.publish(s);
    sink.play();
    watching=true;
    int bad=0;
    for(int pos=0;pos<size;) {
        const int n=std::min(size-pos,199);
        sink.render(audio.data(),n);
        for(int j=0;j<2*n;++j) {
            int logical=2*(pos-warm)+j;
            if(audio[j]!=(logical<0?0.f:expected.main[logical]))++bad;
        }
        pos+=n;
        if(pos<=warm && sink.tick()!=0)++bad;
    }
    sink.stop();
    sink.render(audio.data(),199);
    sink.play();
    sink.jump(Step);
    sink.render(audio.data(),199);
    if(sink.tick()!=Step)++bad;
    while(int n=prior.prime(p,0,131))cold+=n;
    prior.render(p,0,199,audio.data());
    if(!std::equal(audio.begin(),audio.end(),expected.main.begin()))++bad;
    next.continueFrom(prior,199);
    if(next.prime(p,199,127)!=0)++bad;
    next.render(p,199,199,audio.data());
    if(!std::equal(audio.begin(),audio.end(),expected.main.begin()+398))++bad;
    watching=false;
    CHECK(!bad && cold==warm && !allocations && !frees);
    std::cout<<"Transport warm-up, restart, seek and plan handover: no callback allocation or free\n";
}
int note(const Player& player,int id,int t=Master) {
    const auto* slot=player.meters().bus[t].find(id);
    CHECK(slot);
    return slot->voice.noteActive?slot->voice.midiNote:-1;
}
void routed(int hz) {
    auto s=source(120);
    CHECK(s.activate(15));
    auto& tr=s.tracks[15];
    s.rack.instruments[15]=Instrument::midiOut(256);
    tr.placements[0]={PPQ,PPQ};
    tr.clips[0].notes.push_back({s.nextId++,Step,Step,67,85});
    tr.clips[0].notes.push_back({s.nextId++,0,3*Step,60,117});
    add(s,0,100,256);
    add(s,0,100,256);
    add(s,Master,100,256);
    const int id=add(s,Master,100,256);
    auto p=compile(s,hz);
    Player player(p);
    std::vector<float> audio(2*p.frames);
    const int first=p.clock.frame(Step),second=p.clock.frame(2*Step),last=p.clock.frame(3*Step);
    int pos=0;
    auto run=[&](int until,int expected) {
        player.render(p,pos,until-pos,audio.data());
        CHECK(note(player,id)==expected);
        pos=until;
    };
    run(first,60);
    run(first+1,67);
    run(second,67);
    run(second+1,60);
    run(last,60);
    run(last+1,-1);
    // Start in the middle; the simultaneous held set has to be replayed
    // into the *last* processor, not just into the first insert.
    pos=first+3;
    run(pos+1,67);
    run(second+1,60);
    s.rack.instruments[15].midiPort=1;
    auto q=compile(s,hz);
    Player rerouted(q);
    rerouted.continueFrom(player,pos);
    const int lag=rerouted.latencyFrames();
    CHECK(rerouted.prime(q,pos,123)==0);
    rerouted.render(q,pos,lag+1,audio.data());
    CHECK(note(rerouted,id)==-1);
    s.rack.instruments[15].midiPort=256;
    auto back=compile(s,hz);
    Player restart(back);
    restart.render(back,first+3,1,audio.data());
    CHECK(note(restart,id)==67);
    std::cout<<hz<<" Hz: target read at output frame through four serial DSP stages; note priority, release, disconnect and restart\n";
}
// Deliberately test the *encoded audio*, not just the insert's target
// readout. A 220 Hz sample enters track 1; the control notes are on 16.
double component(const Sample& audio,int start,int length,double hz) {
    double re=0,im=0;
    for(int i=0;i<length;++i) {
        const auto angle=2*std::numbers::pi*hz*i/audio.rate;
        const double v=audio.pcm[2*(start+i)]/32768.;
        re+=v*std::cos(angle);
        im+=v*std::sin(angle);
    }
    return 2*std::hypot(re,im)/length;
}
void bounce(int hz) {
    namespace fs=std::filesystem;
    auto s=Song::blank();
    s.minimumTicks=0;
    CHECK(s.activate(0) && s.activate(15));
    auto& carrier=s.tracks[0];
    carrier.name="Vocal";
    const int origin=3*Step;
    carrier.placements[0]={3*PPQ,3*PPQ,origin};
    carrier.clips[0].notes.push_back({s.nextId++,0,3*PPQ,60,127});
    auto sample=std::make_shared<Sample>();
    sample->rate=hz;
    sample->channels=1;
    sample->pcm.resize(2*hz);
    for(int i=0;i<2*hz;++i)sample->pcm[i]=int16_t(std::lround(16000*std::sin(2*std::numbers::pi*220*i/hz)));
    carrier.sample={sample,60};
    auto& control=s.tracks[15];
    control.name="Guide";
    control.placements[0]={2*PPQ,2*PPQ,origin};
    control.clips[0].notes.push_back({s.nextId++,0,2*PPQ,69,101});
    control.clips[0].notes.push_back({s.nextId++,PPQ,3*Step,64,95});
    s.rack.instruments[15]=Instrument::midiOut(42);
    const int id=add(s,0,100,42);
    auto& pitch=s.rack.bus[0].get<Neptunia>(id);
    pitch.speedMs=pitch.glideMs=0;
    add(s,Master,0);
    CHECK(s.valid());
    const auto unique=std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto dir=fs::temp_directory_path()/("ayaori-routed-wav-"+unique);
    CHECK(fs::create_directory(dir));
    struct Cleanup {
        fs::path path;
        ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}
    } cleanup{dir};
    saveSong(s,dir/"vocal.ayaori");
    const auto copy=readSong(dir/"vocal.ayaori");
    CHECK(copy==s);
    ExportSpec mix;
    mix.rate=hz;mix.encoding=Encoding::Pcm16;
    exportSong(copy,dir/"full.wav",mix);
    auto full=readWav(dir/"full.wav");
    const auto p=compile(copy,hz);
    const auto first=p.clock.frame(origin);
    CHECK(full && full->frames()==p.frames);
    auto checkTone=[&](const Sample& data,int ms,double key,double reject) {
        const int from=first+int(hz*ms*.001),length=int(hz*.2);
        const double energy=component(data,from,length,key);
        const double other=component(data,from,length,reject);
        std::cout<<hz<<" Hz WAV +"<<ms<<" ms: "<<key<<" Hz="<<energy<<", "<<reject<<" Hz="<<other<<std::endl;
        CHECK(energy>.05 && energy>other*5);
    };
    checkTone(*full,150,440.,220.);
    checkTone(*full,570,329.6276,220.);
    checkTone(*full,1150,220.,440.);
    auto mismatch=s;
    mismatch.rack.instruments[15].midiPort=41;
    exportSong(mismatch,dir/"wrong.wav",mix);
    auto wrong=readWav(dir/"wrong.wav");
    CHECK(wrong);
    checkTone(*wrong,150,220.,440.);
    auto muted=s;
    muted.tracks[15].mute=true;
    exportSong(muted,dir/"mute.wav",mix);
    CHECK(*readWav(dir/"mute.wav")==*wrong);
    mix.source=Bus::Stems;
    exportSong(s,dir/"stems",mix);
    CHECK(*readWav(dir/"stems"/"01 Vocal.wav")==*full);
    auto silent=readWav(dir/"stems"/"16 Guide.wav");
    CHECK(silent && silent->frames()==full->frames());
    CHECK(std::all_of(silent->pcm.begin(),silent->pcm.end(),[](auto n){return !n;}));
    mix.source=Bus::Mix;
    mix.first=origin+Step;
    mix.end=origin+7*Step;
    exportSong(s,dir/"part.wav",mix);
    auto part=readWav(dir/"part.wav");
    auto begin=full->pcm.begin()+2*p.clock.frame(mix.first);
    CHECK(part && part->frames()==p.clock.frame(mix.end)-p.clock.frame(mix.first));
    CHECK(std::equal(part->pcm.begin(),part->pcm.end(),begin));
    // A selected range which begins in silence reaches the same analysis
    // grid even if its first output block straddles the cold boundary.
    mix.first=Step;
    exportSong(s,dir/"leading.wav",mix);
    auto leading=readWav(dir/"leading.wav");
    CHECK(leading && std::equal(leading->pcm.begin(),leading->pcm.end(),
                               full->pcm.begin()+2*p.clock.frame(mix.first)));
    Player player(p);
    Capture live(p.frames);
    live.run(player,p,0,false,197);
    CHECK(std::equal(full->pcm.begin(),full->pcm.end(),live.main.begin(),[](auto v,float f){return v==quantize(f);}));
    std::cout<<"Reopen + full WAV, selected slice, both stems and live PCM match\n";
}
void syncClock(int hz) {
    auto s=source(105);
    CHECK(s.create(Tempo));
    s.automation.back().keys={{0,105,false},{393,160,false},{PPQ,84,false}};
    const Delay echo{true,true,false,120,Step,62,55,32};
    s.rack.bus[0].add(echo);
    s.rack.bus[Master].add(echo);
    auto dry=compile(s,hz);
    auto& track=s.rack.bus[0];
    auto& main=s.rack.bus[Master];
    auto addFirst=[](FxBus& bus) {
        auto slot=bus.insert(0,Fx::Neptunia);
        CHECK(slot);
        bus.find(slot)->mix=0;
    };
    addFirst(track);
    addFirst(main);
    addFirst(main);
    auto p=compile(s,hz);
    Player ref(dry),fx(p);
    Capture a(p.frames),b(p.frames);
    a.run(ref,dry,0,false,89);
    b.run(fx,p,0,false,257);
    CHECK(a==b);
    std::cout<<hz<<" Hz: tempo-synced feedback on track + master follows absolute clock after PDC\n";
}
void continuousEdit(int hz) {
    auto s=source(120);
    s.removeTrack(1);
    s.removeTrack(2);
    auto& row=s.tracks[0];
    row.clips[0].notes.front().pitch=57;
    const auto id=add(s,0,100,100);
    auto& tuning=s.rack.bus[0].get<Neptunia>(id);
    tuning.speedMs=0;
    tuning.glideMs=270;
    CHECK(s.activate(15));
    s.rack.instruments[15]=Instrument::midiOut(100);
    s.tracks[15].placements[0]={PPQ,PPQ};
    s.tracks[15].clips[0].notes={{s.nextId++,0,PPQ,60,98},{s.nextId++,Step,2*Step,67,99}};
    auto p=compile(s,hz);
    s.tracks[0].name="Renamed while gliding";
    s.minimumTicks=2*PPQ; // changing a future boundary must not pause a held note
    auto q=compile(s,hz);
    Player ref(p),before(p),after(q);
    const int split=p.clock.frame(Step)+hz/36;
    std::vector<float> a(2*p.frames),b(a.size());
    ref.render(p,0,p.frames,a.data());
    before.render(p,0,split,b.data());
    watching=true;
    after.continueFrom(before,split);
    const int warm=after.prime(q,split,256);
    after.render(q,split,p.frames-split,b.data()+2*split);
    watching=false;
    CHECK(warm==0 && !allocations && !frees && a==b);
    std::cout<<hz<<" Hz: equivalent plan during a held-note glide preserves output exactly\n";
}
} // namespace
int main() {
    for(int hz:{8000,44100,48000,96000,192000})compensation(hz);
    shortLoop();transport();
    syncClock(44100);syncClock(48000);
    continuousEdit(44100);continuousEdit(48000);
    routed(44100);routed(48000);
    bounce(44100);bounce(48000);bounce(96000);
}
