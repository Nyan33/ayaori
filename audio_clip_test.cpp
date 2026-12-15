// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include "audio_fades.hpp"
#include "vocal_envelope.hpp"
#include "project.hpp"
#include "export.hpp"
#include "src/devices/transport.hpp"
#include "src/devices/tests/watch_heap.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
using namespace ayaori;
#define REQUIRE(c) do{if(!(c))throw std::runtime_error("audio clip: " #c " (line "+std::to_string(__LINE__)+")");}while(false)
static SamplePtr source(int rate=44100){
    auto s=std::make_shared<Sample>();s->rate=rate;s->channels=2;
    for(int i=0;i<2*rate;++i){
        auto x=int16_t(std::lround(16000.*std::sin((2.*3.141592653589793*440./rate)*i)));
        s->pcm.push_back(x);s->pcm.push_back(-x);
    }
    return s;
}
static void timing(){
    Song s=Song::blank();
    s.minimumTicks=0;s.activate(0);
    auto& sample=s.tracks[0].sample;
    sample={source(),60,2048,2048+44100,AudioRegion{}};
    auto& r=*sample.region;
    REQUIRE(s.valid() && s.endTick()==2*PPQ);
    REQUIRE(sample.read(sample.frames()-.5,0)==.5f*sample.data->at(sample.end()-1,0));
    REQUIRE(sample.read(sample.frames(),0)==0.f && sample.read(-1,0)==0.f);
    REQUIRE(sample.sampler().first==2048 && !sample.sampler().region);
    REQUIRE(sample.sampler(true).frames()==88200);
    REQUIRE(sample.sampler().data==sample.data && sample.sampler(true).data==sample.data);
    r.tick=1900*4*PPQ;
    r.repeats=3;
    int checked=0;
    for(int tempo:{60,97,120,143,200}){
        s.bpm=tempo;
        for(int rate:{8000,44100,48000,96000,192000}){
            const auto time=timelineRange(s,rate,MaxSongTicks);
            for(int cents:{-1200,-202,0,317,1200}){
                r.cents=cents;
                for(auto mode:{AudioMode::Stretch,AudioMode::Resample}){
                    r.mode=mode;r.fit=AudioFit::Original;r.amount=0;
                    auto span=audioSpan(sample,time);
                    REQUIRE(span.first==time.frame(r.tick));
                    const double ratio=mode==AudioMode::Stretch ? 1.:std::exp2(cents/1200.);
                    REQUIRE(span.end==std::llround(double(r.tick)*rate*60/(tempo*PPQ)+3.*rate/ratio));
                    REQUIRE(audioSpan(sample,timeline(s,rate)).valid());
                    r.fit=AudioFit::SourceBpm;r.amount=15000;
                    REQUIRE(audioSpan(sample,time).end==time.frame(r.tick+3*PPQ*5/2));
                    r.fit=AudioFit::Beats;r.amount=3*PPQ;
                    REQUIRE(audioSpan(sample,time).end==time.frame(r.tick+3*PPQ*3));
                    r.fit=AudioFit::Seconds;r.amount=1250;
                    REQUIRE(audioSpan(sample,time).end-time.frame(r.tick)==3*rate*5/4);
                    r.amount=120000;
                    if(time.frame(MaxSongTicks)-time.frame(r.tick)>=360*rate)
                        REQUIRE(audioSpan(sample,time).end-time.frame(r.tick)==360*rate);
                    else REQUIRE(!audioSpan(sample,time).valid());
                    ++checked;
                }
            }
        }
    }
    r.tick=MaxSongTicks-Step; REQUIRE(!s.valid());
    r.tick=1900*4*PPQ;
    r.fit=AudioFit::Beats;r.amount=PPQ;
    const auto at=r.tick;
    s.automation.push_back({s.nextId++,Tempo,{{at,150,false},{at+4*PPQ,115,true}},at,at+4*PPQ,-1});
    REQUIRE(s.valid());
    const auto map=timeline(s,48000);
    const auto span=audioSpan(sample,map);
    for(int i=0;i<=r.repeats;++i)REQUIRE(span.boundary(map,i)==map.frame(at+i*PPQ));
    r.fit=AudioFit::Seconds;r.amount=1250;r.repeats=1;
    REQUIRE(audioSpan(sample,timeline(s,48000)).end-map.frame(at)==60000);
    auto& notes=s.tracks[0].clips[0].notes;
    notes.push_back({s.nextId++,0,PPQ,60,127});REQUIRE(!s.valid());
    notes.clear();REQUIRE(s.valid());
    std::printf("Audio fit: %d rate/pitch/tempo/mode combinations, five durations each + bar 1901 tempo ramp OK\n",checked);
}
// Develop stores AyPlug bank/FX pins after automation bindings. A later
// audioClips extension must not replace either pin or detach shared PCM.
static void mixedSession(){
    auto h=std::make_unique<History>();
    auto& song=h->song;
    song=readSong("ayplug-v16.ayaori");
    auto ay=std::make_shared<AyBinding>(*song.tracks[2].ay.binding);
    ay->bankSha=std::string(64,'b');
    song.tracks[2].ay.binding=ay;
    devices::Neptunia effect;effect.binarySha=std::string(64,'c');
    REQUIRE(song.rack.bus[devices::Master].insert(0,effect,80));
    auto previous=std::make_unique<Song>(song);
    const auto old=encode(song);
    REQUIRE(decode(old)==song && old.find("audioClips")==std::string::npos);
    song.info.title="Studio • 彩";song.info.notes="Private mix notes";
    REQUIRE(song.activate(0) && song.activate(1));
    song.tracks[0].sample={source(8000),60,0,8000,AudioRegion{Step}};
    song.tracks[1].sample=song.tracks[0].sample.sampler();
    song.autoCrossfade=true;
    song.tracks[0].sample.region->fades[0]={FadeRate/16,25,true};
    auto overlap=song.tracks[0].sample;
    overlap.region->tick+=Step;
    overlap.region->fades[1]={FadeRate/8,-17,false};
    song.tracks[0].extraAudio.push_back(overlap);
    REQUIRE(h->commit(*previous));
    const auto combined=encode(song);
    const auto info=combined.find("\"projectInfo\"");
    const auto media=combined.find("\"nativeMedia\"");
    const auto fx=combined.find("\"nativeFx\"");
    const auto audio=combined.find("\"audioClips\"");
    const auto lanes=combined.find("\"audioLanes\"");
    REQUIRE(info<media && media<fx && fx<audio && audio<lanes && lanes!=std::string::npos);
    int version=0; const auto reopened=std::make_unique<Song>(decode(combined,&version));
    REQUIRE(version==17 && *reopened==song && encode(*reopened)==combined);
    REQUIRE(reopened->tracks[0].sample.data==reopened->tracks[1].sample.data);
    REQUIRE(reopened->tracks[0].extraAudio.size()==1);
    REQUIRE(reopened->tracks[0].extraAudio[0].data==reopened->tracks[0].sample.data);
    REQUIRE(h->undo() && song==*previous && encode(song)==old);
    REQUIRE(h->redo() && song==*reopened && encode(song)==combined);
    std::puts("Audio lanes + fades + Project Info + AyPlug bank + external FX: v17 reload, Undo and Redo OK");
}
static void codecTest(){
    Song s=Song::blank();
    for(int i:{0,1,2})s.activate(i);
    auto& a=s.tracks[0].sample;
    a={source(8000),60,100,15000,AudioRegion{Step,AudioMode::Stretch,-700,AudioFit::SourceBpm,12345,2}};
    s.tracks[1].sample=a.sampler();
    s.tracks[2].sample=a.sampler(true);
    s.tracks[1].sample.rootKey=48;
    s.tracks[1].clips[0].notes.push_back({s.nextId++,0,PPQ,48,127});
    s.tracks[2].clips[0].notes.push_back({s.nextId++,Step,PPQ,60,127});
    s.tracks[2].clips[0].notes.back().colorGroup=3;
    auto packed=encode(s);
    int version=0;
    auto loaded=decode(packed,&version);
    REQUIRE(loaded==s && version==17 && encode(loaded)==packed);
    auto ptr=loaded.tracks[0].sample.data;
    REQUIRE(ptr==loaded.tracks[1].sample.data && ptr==loaded.tracks[2].sample.data);
    REQUIRE(packed.size()<100000); // one stereo, 2 s recording, not three
    auto reject=[&](std::string target,std::string replacement){
        auto bad=packed;auto off=bad.find(target);REQUIRE(off!=std::string::npos);
        bad.replace(off,target.size(),replacement);
        bool failed=false;try{(void)decode(bad);}catch(std::exception&){failed=true;}
        REQUIRE(failed);
    };
    reject("[2,1,48,100,15000]","[2,3,48,100,15000]");
    reject("[2,1,48,100,15000]","[2,1,48,100,16001]");
    reject("[2,1,48,100,15000]","[2,1,48,100,100]");
    reject("[3,1,60,0,0]","[3,2,60,0,0]");
    reject("[3,1,60,0,0]","[2,1,60,0,0]");
    reject("0,-700,1,12345,2]","0,-1201,1,12345,2]");
    reject("0,-700,1,12345,2]","3,-700,1,12345,2]");
    reject("0,-700,1,12345,2]","0,-700,1,12345,0]");
    reject("0,-700,1,12345,2]","0,-700,1,12345,33]");
    reject("0,-700,1,12345,2]","0,-700,4,12345,2]");
    reject("0,-700,1,12345,2]","2,-700,1,12345,2]");
    reject("0,-700,1,12345,2]","2,-700,1,12345,2,-1201]");
    reject("0,-700,1,12345,2]","0,-700,1,12345,2,-1200]");
    auto& region=*a.region;
    region.mode=AudioMode::Vocal;region.formant=-317;
    REQUIRE(decode(encode(s))==s);
    loaded.tracks[0].sample.data=source(44100);
    REQUIRE(loaded.tracks[1].sample.data==ptr && loaded.tracks[2].sample.data==ptr);
    REQUIRE(loaded.removeTrack(0));
    auto twice=decode(encode(loaded));
    REQUIRE(twice==loaded && twice.tracks[1].sample.data==twice.tracks[2].sample.data);
    REQUIRE(twice.removeTrack(2) && decode(encode(twice))==twice);
    REQUIRE(decode(encode(Song::blank()),&version)==Song::blank() && version!=17);
}
using Audio=std::vector<float>;
static Audio capture(const Song& s,int rate,int block){
    auto stream=std::make_unique<devices::Stream>(s,rate);
    Audio result(2*stream->plan.frames);
    watching=true;
    for(int i=0;i<stream->plan.frames;i+=block)
        stream->render(i,std::min(block,stream->plan.frames-i),result.data()+i*2);
    watching=false;
    REQUIRE(!allocations && !frees);
    return result;
}
static void checkExport(const Song& s,Bus src,const Audio& expected,int rate){
    namespace fs=std::filesystem;
    auto file=fs::temp_directory_path()/("ayaori-clip-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    REQUIRE(!fs::exists(file));
    exportSong(s,file,{Encoding::Pcm16,src,rate});
    auto actual=readWav(file);fs::remove(file);
    REQUIRE(actual->pcm.size()==expected.size());
    for(size_t i=0;i<expected.size();++i)REQUIRE(actual->pcm[i]==quantize(expected[i]));
}
static double hz(const Audio& pcm,int rate,int first,int end){
    int start=-1,last=-1,cycles=0;
    for(int i=first+1;i<end;++i){
        if(pcm[2*i-2]<=0 && pcm[2*i]>0){
            if(start<0)start=i;
            else ++cycles;
            last=i;
        }
    }
    REQUIRE(last>start);
    return double(rate)*cycles/(last-start);
}
static void resample(){
    Song s=Song::blank();s.minimumTicks=0;s.activate(0);
    auto& track=s.tracks[0];track.gain=100;
    track.sample={source(),60,0,0,AudioRegion{PPQ,AudioMode::Resample,1200}};
    for(int rate:{8000,44100,48000,96000,192000}){
        auto plan=compile(s,rate);
        REQUIRE(plan.tones.empty() && plan.events.empty() && plan.audio[0]);
        REQUIRE(plan.frames==rate*3/2);
        auto pcm=capture(s,rate,127);
        REQUIRE(std::abs(hz(pcm,rate,rate/2,plan.frames)-880)<.25);
        REQUIRE(std::all_of(pcm.begin(),pcm.begin()+rate,[](float x){return x==0;}));
        Audio blocks(pcm.size());
        for(int i=0;i<plan.frames;i+=313)renderTrack(plan,0,i,std::min(313,plan.frames-i),blocks.data()+2*i);
        REQUIRE(pcm==blocks);
        std::fill(blocks.begin(),blocks.end(),0);
        render(plan,0,plan.frames,blocks.data());
        REQUIRE(pcm==blocks);
        track.gain=50;track.balance=0;
        auto half=compile(s,rate);
        REQUIRE(half.audio[0]==plan.audio[0]);
        render(half,0,half.frames,blocks.data());
        for(size_t i=0;i<pcm.size();i+=2)REQUIRE(blocks[i]==.5f*pcm[i] && !blocks[i+1]);
        track.gain=100;track.balance=50;
    }
    track.sample.region->repeats=3;
    auto pcm=capture(s,Rate,251);
    REQUIRE(std::equal(pcm.begin()+Rate,pcm.begin()+3*Rate,pcm.begin()+3*Rate));
    auto plan=compile(s);
    track.sample.data=source(32000);
    REQUIRE(compile(s).audio[0]!=plan.audio[0]); // cannot reuse a stale print
    track.sample.data=plan.samples[0].data;
    checkExport(s,Bus(0),pcm,Rate);
    auto& graph=s.rack.routing;
    graph.groups.front()={"Pre-Master",50,false,true};
    REQUIRE(graph.connect(0,devices::FirstBus,true));
    s.rack.bus[devices::FirstBus].append(devices::Utility{true,false,30});
    const auto mix=capture(s,Rate,113);
    REQUIRE(mix!=pcm && capture(decode(encode(s)),Rate,257)==mix);
    checkExport(s,Bus::Mix,mix,Rate);checkExport(s,Bus(0),pcm,Rate);
    std::puts("Audio playback: 440 to 880 Hz, stereo, fader/cache, repeats, routing and stem export OK");
}
static void stretch(){
    auto s=Song::blank();s.minimumTicks=0;s.activate(0);
    auto& track=s.tracks[0];track.gain=100;
    track.sample={source(),60,0,44100,AudioRegion{0,AudioMode::Stretch,0,AudioFit::Beats,2*PPQ,1}};
    for(int bpm:{75,120,190})for(int cents:{-1200,0,317,1200}){
        s.bpm=bpm;track.sample.region->cents=cents;
        auto pcm=capture(s,Rate,127);
        const auto plan=compile(s);
        REQUIRE(int(pcm.size())==2*plan.clock.frame(2*PPQ));
        const double pitch=hz(pcm,Rate,2400,int(pcm.size()/2)-2400);
        REQUIRE(std::abs(pitch-440.*std::exp2(cents/1200.))<.5);
        for(size_t i=2;i<pcm.size();i+=2){
            REQUIRE(pcm[i]==-pcm[i+1]);
            REQUIRE(std::abs(pcm[i]-pcm[i-2])<.075f);
        }
        // Random-access, not previous-block history.
        for(int p=plan.frames-37;p>=0;p-=613){
            std::array<float,74> block{};
            render(plan,p,37,block.data());
            REQUIRE(std::equal(block.begin(),block.end(),pcm.begin()+2*p));
        }
        if(cents==317)checkExport(decode(encode(s)),Bus::Mix,pcm,Rate);
    }
    std::puts("Stretch: 12 independent BPM/pitch settings, stereo phase, seek and export OK");
}
static void attacks(){
    int tested=0;
    for(int sr:{44100,48000}){
        auto s=std::make_shared<Sample>();s->rate=sr;s->channels=1;s->pcm.resize(sr);
        for(int hit=1;hit<=7;hit++)s->pcm[sr*hit/10]=24000;
        for(int rate:{8000,44100,48000,96000,192000})for(int mode=0;mode<4;++mode){
            const int tick=mode>=2?1900*4*PPQ:0;
            Song song=Song::blank();
            const int from[]={60,150,175,200},to[]={200,115,175,60};
            song.automation.push_back({song.nextId++,Tempo,{{tick,from[mode],false},{tick+4*PPQ,to[mode],true}},tick,tick+4*PPQ});
            auto clock=timeline(song,rate);
            for(int cents:{-1200,-701,-1,0,317,1200}){
                SampleSlot sample{s,60,0,0,AudioRegion{tick,AudioMode::Stretch,cents,AudioFit::Beats,4*PPQ,1}};
                const auto clip=prepareAudio(sample,clock);
                const auto span=audioRange(*clip);
                std::vector<float> pcm(2*(span.end-span.first));
                readAudio(*clip,span.first,span.end-span.first,pcm.data());
                int hits=0;
                for(int hit=1;hit<=7;++hit){
                    ++tested;
                    int at=clock.frame(tick+4*PPQ*hit/10)-span.first;
                    REQUIRE(pcm[2*at]>.7f);
                }
                bool previous=false;
                for(size_t i=0;i<pcm.size();i+=2){
                    bool on=pcm[i]>.02f;
                    if(on&&!previous)hits++;
                    previous=on;
                }
                REQUIRE(hits==7); // no duplicate attacks from overlapping grains
            }
        }
    }
    std::printf("Stretch: %d transient positions without extra/missing attacks\n",tested);
}
static void edges(){
    int total=0;
    for(int sr:{8000,44100,48000,96000,192000}){
        auto src=std::make_shared<Sample>();src->rate=sr;src->channels=1;src->pcm.resize(sr*3);
        Song song=Song::blank();song.activate(0);song.minimumTicks=0;
        auto& sample=song.tracks[0].sample;
        sample={src,60,0,0,AudioRegion{}};
        for(int bpm:{60,95,120,143,200}){
            song.bpm=bpm;
            for(int rate:{8000,44100,48000,96000,192000}){
                for(int seed=1;seed<80;++seed){
                    int first=4*1900*PPQ+(seed%13)*Step;
                    int note=1+seed%10;
                    int length=int(std::lround(60.*note*sr/(4.*bpm)))+(seed%7-3);
                    if(length>src->frames())continue;
                    sample.last=length;sample.region->tick=first;
                    auto clock=timeline(song,rate);
                    auto span=audioSpan(sample,clock);
                    auto n=std::llround(double(first)*rate*60/(bpm*PPQ)+double(length)*rate/sr)-clock.frame(first);
                    ++total;
                    REQUIRE(span.valid() && span.end-span.first==n);
                }
            }
        }
    }
    std::printf("Audio fit: %d fractional boundaries at bar 1901 OK\n",total);
}
static SamplePtr vowel(double f0){
    // Deterministic voiced source, not a listening test. A glottal harmonic
    // series with two broad resonances and a small pitch vibrato.
    auto sample=std::make_shared<Sample>();sample->rate=44100;sample->channels=1;
    constexpr double tau=6.283185307179586;
    for(int i=0;i<sample->rate;++i){
        double t=double(i)/sample->rate;
        double phase=t*f0+.025*std::sin(tau*5*t);
        double x=0;
        for(int k=1;k<=28;++k){
            const auto peak=[&](double centre,double width){
                auto d=(k*f0-centre)/width;return std::exp(-.5*d*d);
            };
            x+=std::sin(tau*phase*k)*(.55/k+peak(700,75)+.48*peak(1190,100));
        }
        sample->pcm.push_back(int16_t(std::lround(4800*x)));
    }
    return sample;
}
static void voiced(){
    Song song=Song::blank();song.minimumTicks=0;song.activate(0);
    auto& track=song.tracks[0];track.gain=100;
    double lowest=1,worst=0;int windows=0;
    for(int f0:{110,220,330}){
        track.sample={vowel(f0),60,0,0,AudioRegion{0,AudioMode::Stretch,0,AudioFit::SourceBpm,12000}};
        for(int bpm:{75,120,190})for(int cents:{-701,0,505,1200}){
            song.bpm=bpm;track.sample.region->cents=cents;
            const auto pcm=capture(song,Rate,279);
            double period=Rate/(f0*std::exp2(cents/1200.));
            for(int i=Rate/20;i+Rate/20<int(pcm.size()/2);i+=Rate/20){
                double best=-1.;int delay=0;
                for(int d=int(period*.92);d<=int(period*1.08);++d){
                    double x=0,y=0,z=0;
                    for(int j=i;j<i+Rate/20;++j){
                        float a=pcm[2*j],b=pcm[2*(j-d)];
                        x+=a*a;y+=b*b;z+=a*b;
                    }
                    REQUIRE(x>1 && y>1);
                    double score=z/std::sqrt(x*y);
                    if(score>best){best=score;delay=d;}
                }
                ++windows;
                lowest=std::min(lowest,best);worst=std::max(worst,std::abs(delay/period-1));
            }
        }
    }
    REQUIRE(lowest>.95 && worst<.015);
    std::printf("Audio voiced: %d windows, min corr %.3f, max period deviation %.2f%%\n",windows,lowest,100*worst);
}
static SamplePtr resonances(int rate,int fundamental){
    // Two known vowel resonances; a pitch-independent moving-envelope
    // estimate must move BOTH peaks without swapping stereo polarity.
    auto sample=std::make_shared<Sample>();sample->rate=rate;sample->channels=2;
    constexpr double tau=6.283185307179586;
    for(int i=0;i<rate/2;++i){
        double x=0;
        for(int k=1;k<=std::min(64,rate/(2*fundamental));++k){
            const auto peak=[&](double centre,double width){
                auto d=(k*fundamental-centre)/width;return std::exp(-.5*d*d);
            };
            x+=std::sin(tau*double(i)/rate*fundamental*k)*(.07+peak(800,155)+.7*peak(2300,210));
        }
        auto v=int16_t(std::lround(1800*x));
        sample->pcm.push_back(v);sample->pcm.push_back(-v);
    }
    return sample;
}
static double powerAt(const Audio& pcm,int rate,double hz){
    // Goertzel at known partials, only in the steady part of the take.
    const double multiplier=2.*std::cos(6.283185307179586*hz/rate);
    double x=0,y=0;
    const int frames=int(pcm.size()/2);
    for(int i=frames/4;i<frames*3/4;++i){
        const double next=pcm[2*i]+multiplier*x-y;
        y=x;x=next;
    }
    return x*x+y*y-multiplier*x*y;
}
static double resonanceError(const Audio& pcm,int rate,double fundamental,double shift){
    double p1=0,p2=0,first=0,second=0;
    for(double f=fundamental;f<rate/2. && f<4000;f+=fundamental){
        auto power=powerAt(pcm,rate,f);
        if(f<1500*shift && power>p1){p1=power;first=f;}
        if(f>=1500*shift && power>p2){p2=power;second=f;}
    }
    return std::max(std::abs(first-800*shift),std::abs(second-2300*shift))/fundamental;
}
static void envelope(){
    int tested=0;
    double polarity=0,error=0;
    for(int rate:{8000,44100,48000,96000})for(int hz:{100,140,200,280}){
        SampleSlot s{resonances(rate,hz)};
        REQUIRE(!vocalEnvelope(s,0));
        for(int shift:{-700,-500,500,700}){
            auto buffer=vocalEnvelope(s,shift);
            REQUIRE(buffer && buffer->size()==s.data->pcm.size());
            REQUIRE(buffer==vocalEnvelope(s,shift));
            for(int i=0;i<s.frames();++i){
                REQUIRE(std::isfinite((*buffer)[2*i]) && std::isfinite((*buffer)[2*i+1]));
                polarity=std::max(polarity,std::abs(double((*buffer)[2*i]+(*buffer)[2*i+1])));
            }
            error=std::max(error,resonanceError(*buffer,rate,hz,std::exp2(shift/1200.)));
            ++tested;
        }
    }
    REQUIRE(error<1 && polarity<.00001);
    auto sample=std::make_shared<Sample>();sample->rate=48000;sample->channels=1;
    sample->pcm.assign(48000,0);
    for(int i:{0,123,128,999,47871,47999})sample->pcm[i]=20000;
    SampleSlot cut{sample,60,128,47872};
    auto isolated=vocalEnvelope(cut,-300);
    REQUIRE(isolated && isolated->size()==size_t(cut.frames()));
    for(int i=0;i<cut.frames();++i)REQUIRE(std::abs(cut.read(i,0)-(*isolated)[i])<1e-5);
    std::printf("Vocal envelope: %d anti-phase vowels, worst peak %.2f harmonic, polarity %.2g\n",tested,error,polarity);
}
static void controlled(){
    auto s=Song::blank();s.minimumTicks=0;s.activate(0);
    auto& track=s.tracks[0];track.gain=100;
    double worst=0,polarity=0,weakest=1;
    int count=0;
    for(int f0:{100,140,200,280}){
        track.sample={resonances(44100,f0),60,0,0,AudioRegion{0,AudioMode::Vocal,0,AudioFit::Beats,PPQ}};
        auto& r=*track.sample.region;
        for(int bpm:{75,120,190})for(int pitch:{-700,-300,0,315,700})for(int colour:{-500,0,500}){
            s.bpm=bpm;r.cents=pitch;r.formant=colour;
            const auto buffer=capture(s,Rate,173);
            const auto fundamental=f0*std::exp2(pitch/1200.);
            const auto error=resonanceError(buffer,Rate,fundamental,std::exp2(colour/1200.));
            REQUIRE(int(buffer.size())==2*timeline(s,Rate).frame(PPQ));
            double best=-1;
            const int frames=int(buffer.size()/2);
            const auto period=Rate/fundamental;
            for(int d=int(period)-1;d<=int(period)+2;++d){
                double x=0,y=0,z=0;
                for(int i=frames/4;i<frames*3/4;++i){
                    float a=buffer[2*i],b=buffer[2*(i-d)];
                    x+=a*a;y+=b*b;z+=a*b;
                }
                REQUIRE(x>1 && y>1);
                best=std::max(best,z/std::sqrt(x*y));
            }
            weakest=std::min(weakest,best);
            worst=std::max(worst,error);
            for(size_t i=0;i<buffer.size();i+=2)
                polarity=std::max(polarity,std::abs(double(buffer[i]+buffer[i+1])));
            ++count;
        }
    }
    REQUIRE(worst<1.10 && weakest>.90 && polarity<.00001);
    auto& r=*track.sample.region;
    r.formant=1201;REQUIRE(!s.valid());
    r.formant=-1201;REQUIRE(!s.valid());
    r.formant=-500;r.mode=AudioMode::Stretch;REQUIRE(!s.valid());
    r.mode=AudioMode::Vocal;
    const auto wet=capture(s,Rate,256);
    REQUIRE(capture(s,Rate,127)==wet);
    auto reopened=decode(encode(s));
    REQUIRE(reopened==s && capture(reopened,Rate,509)==wet);
    checkExport(reopened,Bus::Mix,wet,Rate);
    r.formant=r.cents;const auto neutral=capture(s,Rate,71);
    REQUIRE(neutral!=wet);
    r.formant=0;r.mode=AudioMode::Stretch;
    REQUIRE(capture(s,Rate,71)==neutral);
    std::printf("Vocal pitch/formant: %d combinations, worst peak %.2f harmonic, min corr %.3f, polarity %.2g\n",count,worst,weakest,polarity);
}
static SampleSlot pad(int tick,int ticks,int16_t level=8192){
    auto src=std::make_shared<Sample>();src->rate=8000;src->channels=1;
    src->pcm.assign(8000,level);
    return {src,60,0,0,AudioRegion{tick,AudioMode::Resample,0,AudioFit::Beats,ticks}};
}
static void edgeFades(){
    auto s=Song::blank();s.minimumTicks=0;s.activate(0);
    auto& t=s.tracks[0];t.gain=100;
    t.sample=pad(0,4*PPQ);
    auto& r=*t.sample.region;
    r.fades[0]={FadeRate/2};r.fades[1]={FadeRate/4,0,true};
    auto pcm=capture(s,Rate,127);
    const int n=2*Rate;
    REQUIRE(pcm[0]==0.f && pcm.back()==0.f);
    REQUIRE(std::abs(pcm[Rate/2]-.125f)<.00001f);
    REQUIRE(std::abs(pcm[2*(n-Rate/16)]-.0390625f)<.0001f);
    REQUIRE(pcm==capture(decode(encode(s)),Rate,257));
    checkExport(s,Bus(0),pcm,Rate);
    auto dry=prepareAudio(t.sample,timeline(s,Rate));
    Audio isolated(pcm.size());readAudio(*dry,0,n,isolated.data());REQUIRE(isolated==pcm);
    auto prior=t.sample;
    for(int bend:{-100,-50,0,50,100})for(bool smooth:{false,true}){
        FadeEdge a{1001,-1,smooth,bend},b{1001,-1,smooth,-bend};
        float last=-1;
        for(int i=0;i<=1000;++i){
            const auto v=a.value(i);
            REQUIRE(v>=last && v<=1 && std::abs(v+b.value(1000-i)-1.)<1e-6);
            last=v;
        }
    }
    r.fades[0].tension=-60;
    REQUIRE(capture(s,Rate,37)[Rate/2]<pcm[Rate/2]);
    r.fades[0].tension=60;
    REQUIRE(capture(s,Rate,37)[Rate/2]>pcm[Rate/2]);
    r.repeats=3;
    auto loops=capture(s,Rate,99);
    REQUIRE(loops[0]==0 && loops.back()==0 && loops[2*n]==.25f && loops[4*n]==.25f);
    r.repeats=1;r.fit=AudioFit::Original;r.amount=0;t.sample.last=400;
    const auto trimmed=capture(s,Rate,101);
    REQUIRE(trimmed.size()>=4800 && trimmed[0]==0 && trimmed[2400]>0);
    for(size_t i=4798;i<trimmed.size();++i)REQUIRE(trimmed[i]==0);
    REQUIRE(r.fades[0].duration==FadeRate/2 && t.sample.data==prior.data);
    std::puts("Audio fades: linear, curved, S, isolated audition, trim and clip repeats OK");
}
static void automaticFades(){
    auto s=Song::blank();s.minimumTicks=0;s.activate(0);
    auto& t=s.tracks[0];t.gain=100;
    // Storage order is deliberately reversed. A late origin must never
    // cause the exporter to skip the first clip.
    t.sample=pad(2*PPQ,4*PPQ,16384);
    t.extraAudio.push_back(pad(0,4*PPQ));
    REQUIRE(!s.autoCrossfade && s.valid());
    const auto plain=capture(s,Rate,512);
    REQUIRE(plain[0]==.25f && plain[3*Rate]==.75f);
    s.autoCrossfade=true;
    const auto mix=capture(s,Rate,137);
    REQUIRE(mix[0]==.25f && mix[2*Rate]==.25f && mix[4*Rate-2]==.5f);
    REQUIRE(std::abs(mix[3*Rate]-.375f)<.00001f);
    REQUIRE(mix==capture(s,Rate,513));
    auto reloaded=decode(encode(s));
    REQUIRE(reloaded==s && capture(reloaded,Rate,127)==mix);
    checkExport(s,Bus(0),mix,Rate);checkExport(s,Bus::Mix,mix,Rate);
    t.gain=50;
    const auto quiet=capture(s,Rate,87);
    for(size_t i=0;i<mix.size();++i)REQUIRE(quiet[i]==mix[i]*.5f);
    t.gain=100;
    // Manually pinned boundaries (including hard cuts) remain exact.
    auto& left=t.extraAudio[0].region->fades[1];
    left={0};
    REQUIRE(capture(s,Rate,129)[3*Rate]>.49f);
    left={FadeRate/2,-38,true};
    t.sample.region->tick=3*PPQ;
    auto map=LaneFades(t,timeline(s,44100),true);
    REQUIRE(map.clips[1].edge[1].frames==22050 && map.clips[1].edge[1].tension==-38);
    s.autoCrossfade=false;
    REQUIRE(capture(s,Rate,257)[4*Rate-2]==.5f);
    REQUIRE(decode(encode(s))==s);
    t.sample.region->tick=4*PPQ;left={};
    const auto adjacent=capture(s,Rate,31);
    s.autoCrossfade=true;REQUIRE(capture(s,Rate,117)==adjacent);
    s.activate(1);s.tracks[1].sample=t.extraAudio.front();t.extraAudio.clear();
    t.sample.region->tick=2*PPQ;
    const auto split=capture(s,Rate,31);
    s.autoCrossfade=false;REQUIRE(capture(s,Rate,257)==split);
    std::puts("Auto crossfade: aligned WAV/stem, gain, reverse order, adjacent, manual edges, OFF and separate rows OK");
}
static void containedFades(){
    auto s=Song::blank();s.minimumTicks=0;s.autoCrossfade=true;s.activate(0);
    auto& t=s.tracks[0];t.gain=100;
    t.sample=pad(0,8*PPQ);t.extraAudio.push_back(pad(2*PPQ,4*PPQ,16384));
    const auto mix=capture(s,Rate,107);
    REQUIRE(mix[2*Rate]==.25f && mix[4*Rate]==.5f && mix[6*Rate-2]==.25f);
    REQUIRE(std::abs(mix[5*Rate/2]-.375f)<.00001f && std::abs(mix[11*Rate/2]-.375f)<.00001f);
    // Contained B returns to A while C crosses both. For identical input
    // the total envelope should stay at unity through every single frame.
    t.extraAudio[0].data=t.sample.data;
    t.extraAudio.push_back(pad(4*PPQ,6*PPQ));t.extraAudio[1].data=t.sample.data;
    t.extraAudio.push_back(pad(5*PPQ,8*PPQ));t.extraAudio[2].data=t.sample.data;
    const auto before=encode(s);
    const auto restored=decode(before);
    REQUIRE(restored==s && encode(restored)==before && before.size()<30000);
    for(const auto& item:restored.tracks[0].extraAudio)REQUIRE(item.data==restored.tracks[0].sample.data);
    auto time=timeline(s,Rate);
    auto plan=prepareLane(t,time,true);
    for(int at:{0,Rate,Rate*2,Rate*3,Rate*4-100,Rate*5,Rate*6}){
        std::array<float,128> slice{};
        watching=true;readAudio(*plan,at,64,slice.data());watching=false;
        REQUIRE(!allocations && !frees);
        for(float value:slice)REQUIRE(std::abs(value-.25f)<1e-6f);
    }
    for(int rate:{8000,44100,48000,96000}){
        auto levels=LaneFades(t,timeline(s,rate),true);
        for(auto& segment:levels.slices)for(int f=segment.first;f<segment.end;++f){
            float sum=0;for(float v:levels.levels(segment,f))sum+=v;
            REQUIRE(std::abs(sum-1.f)<1e-6f);
        }
    }
    s.automation.push_back({s.nextId++,Tempo,{{0,150,false},{12*PPQ,83,true}},0,12*PPQ,-1});
    t.extraAudio[0].region->mode=AudioMode::Stretch;
    t.extraAudio[0].region->cents=200;
    auto bpm=capture(s,44100,121);
    REQUIRE(bpm==capture(decode(encode(s)),44100,99));
    checkExport(s,Bus::Mix,bpm,44100);
    std::puts("Contained return, 4-way unity, tempo ramp, seek, shared PCM, 8/44.1/48/96 kHz OK");
}
static void longLane(){
    auto h=std::make_unique<History>();
    auto& s=h->song;s=Song::blank();s.minimumTicks=0;s.autoCrossfade=true;s.activate(0);
    auto& t=s.tracks[0];t.gain=100;t.sample=pad(0,PPQ);
    for(int i=1;i<MaxAudioClips;++i){
        auto clip=t.sample;
        clip.region->tick=i*28*PPQ;
        clip.region->label="Glass · "+std::to_string(i);
        t.extraAudio.push_back(clip);
    }
    auto before=std::make_unique<Song>(s);
    auto& last=*t.extraAudio.back().region;last.tick=1900*4*PPQ;
    last.fades[0]={Rate/8,-29,true};last.fades[1]={0};
    REQUIRE(h->commit(*before));
    const auto wire=encode(s);
    REQUIRE(wire.size()<65000);
    auto loaded=std::make_unique<Song>(decode(wire));
    REQUIRE(*loaded==s && encode(*loaded)==wire);
    const auto plan=std::make_unique<Plan>(compile(*loaded,44100));
    const auto first=plan->clock.frame(last.tick);
    std::array<float,32> out{};
    watching=true;
    renderTrack(*plan,0,first-8,16,out.data());
    watching=false;
    REQUIRE(!allocations && !frees && out[16]==0 && out[18]>0);
    REQUIRE(h->undo() && s==*before && h->redo() && s==*loaded);
    for(auto invalid:{"-2,-29,1","6000,-101,1","6000,-29,2"}){
        std::string bad=wire;
        const auto offset=bad.find("6000,-29,1");REQUIRE(offset!=bad.npos);
        bad.replace(offset,10,invalid);
        bool failed=false;try{(void)decode(bad);}catch(std::exception&){failed=true;}
        REQUIRE(failed);
    }
    t.extraAudio.push_back(t.sample);REQUIRE(!s.valid());
    t.extraAudio.assign(MaxLaneVoices,t.sample);REQUIRE(!s.valid());
    t.extraAudio.pop_back();REQUIRE(s.valid());
    std::printf("Long audio lane: %d clips, bar 1901, v17 restore, Undo/Redo, bounded polyphony + invalid edits OK\n",MaxAudioClips);
}
static void transitionsAndBudget(){
    auto h=std::make_unique<History>();
    auto& song=h->song;
    song=Song::blank();song.autoCrossfade=true;
    const auto empty=encode(song);
    REQUIRE(empty.find("audioLanes")!=empty.npos && empty.find("audioClips")==empty.npos);
    REQUIRE(decode(empty)==song);
    song.autoCrossfade=false;
    const auto initial=encode(song);REQUIRE(initial.find("audioLanes")==initial.npos);
    song=readSong("ayplug-v16.ayaori");
    auto ay=std::make_shared<AyBinding>(*song.tracks[2].ay.binding);
    ay->bankSha=std::string(64,'b');song.tracks[2].ay.binding=ay;
    devices::Neptunia effect;effect.binarySha=std::string(64,'c');
    REQUIRE(song.rack.bus[devices::Master].insert(0,effect,80));
    auto previous=std::make_unique<Song>(song);
    song.autoCrossfade=true;REQUIRE(song.activate(0) && song.activate(1));
    auto& t=song.tracks[0];t.sample=pad(Step,4*PPQ);
    auto b=pad(2*PPQ,4*PPQ,16384);
    b.region->fades[1]={FadeRate/2,80,true};b.region->label="Glass · 雨";
    auto c=pad(3*PPQ,PPQ,-8192);
    t.extraAudio={b,c,c};
    song.tracks[1].sample=b.sampler();
    REQUIRE(h->commit(*previous));
    const auto wire=encode(song);
    auto restored=std::make_unique<Song>(decode(wire));
    REQUIRE(wire.find("nativeMedia")<wire.find("nativeFx") && wire.find("nativeFx")<wire.find("audioClips"));
    REQUIRE(wire.find("audioClips")<wire.find("audioLanes") && wire.find("audioLanes")!=wire.npos);
    REQUIRE(*restored==song && encode(*restored)==wire);
    const auto& lane=restored->tracks[0];
    REQUIRE(lane.audioAt(1).data==restored->tracks[1].sample.data && lane.audioAt(2).data==lane.audioAt(3).data);
    REQUIRE(h->undo() && song==*previous && h->redo() && song==*restored);
    // A long project with repeated shared vocal analysis is cheap. Many
    // different full-length formant buffers must fail before allocation.
    song=Song::blank();song.activate(0);
    auto recording=std::make_shared<Sample>();recording->rate=48000;recording->channels=2;
    recording->pcm.assign(MaxPcmSamples,1024);
    t.sample={recording,60,0,0,AudioRegion{0,AudioMode::Vocal,0,AudioFit::Original,0,1,100}};
    for(int i=1;i<40;++i){
        auto take=t.sample;
        take.region->tick=i*64*PPQ;
        t.extraAudio.push_back(take);
    }
    REQUIRE(song.valid());
    for(int i=1;i<40;++i)t.audioAt(i).region->formant+=i;
    REQUIRE(!song.withinRenderBudget() && !song.valid());
    std::puts("Empty project, v17 AyPlug bank/FX with linked audio and independent vocal analysis budget OK");
}
int main(){transitionsAndBudget();edgeFades();automaticFades();containedFades();longLane();controlled();envelope();voiced();timing();codecTest();mixedSession();resample();stretch();attacks();edges();return 0;}
