// SPDX-License-Identifier: GPL-3.0-only
#include "sound.hpp"
#include "project.hpp"
#include "src/devices/tests/check.hpp"
#include "src/devices/tests/watch_heap.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

namespace {
using namespace ayaori;
using State=ui::LiveMonitor::State;
using Block=std::array<float,keys::Frames*2>;
bool audible(const Block& b) {
    return std::any_of(b.begin(),b.end(),[](float v){return std::abs(v)>.001f;});
}
template<class Fn> void waitFor(Fn condition,int limit=5000) {
    QElapsedTimer timer;
    timer.start();
    while(!condition()) {
        CHECK(timer.elapsed()<limit);
        QThread::msleep(2);
    }
}
template<class T> void send(const T& t) {
    CHECK(std::fwrite(&t,1,sizeof t,stdout)==sizeof t && std::fflush(stdout)==0);
}
// A test-only child; no SDK or audio device required to inject failures.
int fixture(const QString& mode) {
#ifdef _WIN32
    _setmode(_fileno(stdout),_O_BINARY);
    _setmode(_fileno(stdin),_O_BINARY);
#endif
    if(mode=="bad-hello"){auto h=keys::Hello{};h.frames=512;send(h);return 0;}
    send(keys::Hello{});
    if(mode=="exit")return 1;
    for(;;) {
        keys::Request req;
        if(std::fread(&req,1,sizeof req,stdin)!=sizeof req)return 1;
        if(req.op==keys::Op::Close)return 0;
        if(mode=="burst" && req.sequence==8){
            // Receipt of request nine proves the first eight replies have
            // reached the ring. Do not rely on a fixed sleep on a busy CI VM.
            QFile marker(QCoreApplication::arguments().at(4)+".ready");
            CHECK(marker.open(QIODevice::WriteOnly|QIODevice::NewOnly));
        }
        if(mode=="stall"){QThread::sleep(8);return 1;}
        if(mode=="truncate"){send(req.sequence);return 1;}
        keys::Packet packet;
        packet.sequence=req.sequence+(mode=="wrong-sequence");
        packet.stereo.fill(mode=="nan"?std::numeric_limits<float>::quiet_NaN():.25f);
        if(mode=="late" && req.sequence==1) {
            QThread::msleep(220);
            packet.stereo.fill(.9f);
        }
        send(packet);
    }
}

void pull(ui::Sound& sound,Block& out) {
    watching=true;
    sound.pull(out.data(),keys::Frames);
    watching=false;
    CHECK(!allocations && !frees);
}

void faults() {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    auto binding=std::make_shared<VstBinding>(VstBinding{std::string(32,'a'),std::string(64,'b'),{1}});
    Song song;
    song.tracks[2].external.binding=binding;
    ui::Sound sound(true,true);
    sound.publish(compile(song));
    auto& live=sound.liveKeys;
    auto start=[&](QString mode){
        QFile file(dir.filePath(mode));
        CHECK(file.open(QIODevice::WriteOnly));
        file.close();
        CHECK(live.start(QCoreApplication::applicationFilePath(),file.fileName(),2,binding,256));
    };
    Block out;
    CHECK(!live.note(60,100));
    for(const auto* mode:{"bad-hello","exit","truncate","wrong-sequence","nan"}) {
        start(mode);
        live.note(60,112);
        waitFor([&]{return live.state()==State::Failed;});
        CHECK(!live.error().isEmpty() && !live.note(67,100));
        pull(sound,out);CHECK(!audible(out));
    }
    start("stall");
    CHECK(live.note(60,100));
    waitFor([&]{return live.state()==State::Ready;});
    QElapsedTimer timer;
    timer.start();
    for(int i=0;i<4000;++i){pull(sound,out);CHECK(!audible(out));}
    CHECK(live.state()==State::Ready);
    std::cout<<"4000 audio pulls while child stalled: "<<timer.elapsed()<<" ms, "
             <<allocations<<" allocations, "<<frees<<" frees\n";
    waitFor([&]{return live.state()==State::Failed;});
    start("good");
    CHECK(!live.note(128,100) && !live.note(60,-1) && live.note(60,100));
    waitFor([&]{pull(sound,out);return audible(out);});
    CHECK(out.front()==song.tracks[2].gain*.01f*.25f);
    sound.stop();
    pull(sound,out);CHECK(!audible(out) && live.state()==State::Off);
    start("stall");
    for(int i=0;i<500 && live.state()!=State::Failed;++i)live.note(60,100);
    CHECK(live.state()==State::Failed);
    start("good");
    CHECK(live.note(69,90));
    waitFor([&]{pull(sound,out);return audible(out);});
    song.master=50;
    song.tracks[2].gain=40;
    song.tracks[2].balance=25;
    sound.publish(compile(song));
    waitFor([&]{pull(sound,out);return audible(out);});
    CHECK(std::abs(out[0]-.05f)<1.e-6f && std::abs(out[1]-.025f)<1.e-6f);
    // A monitored key must never leak around a disconnected Mixer route.
    song.rack.routing.groups.front()={"Pre-Master",50};
    CHECK(song.rack.routing.connect(2,devices::FirstBus,true));
    song.rack.routing.groups.front().pan=0;
    sound.publish(compile(song));
    waitFor([&]{pull(sound,out);return audible(out);});
    CHECK(std::abs(out[0]-.025f)<1.e-6f && !out[1]);
    CHECK(song.rack.routing.connect(devices::FirstBus,devices::Master));
    sound.publish(compile(song));pull(sound,out);CHECK(!audible(out));
    song.rack.routing={};
    song.tracks[2].mute=true;
    sound.publish(compile(song));
    pull(sound,out);CHECK(!audible(out));
    song.tracks[2].mute=false;
    sound.publish(compile(song));
    CHECK(sound.requestedBuffer()==256);
    CHECK(sound.configure({},512) && live.state()==State::Off);
    pull(sound,out);CHECK(!audible(out));
    const auto missed=live.missedPulls(),late=live.lateBlocks();
    start("late");
    CHECK(live.note(60,100));
    waitFor([&]{pull(sound,out);return audible(out);});
    waitFor([&]{
        pull(sound,out);
        CHECK(out[0]<.06f); // .9 instead of .25 would give .18
        return live.lateBlocks()>late && audible(out);
    });
    CHECK(live.missedPulls()>missed);
    sound.stop();
    std::cout<<"Bad handshake, exit, truncation, sequence, NaN, timeout, overflow, restart and stop passed\n";
    std::cout<<"Track gain, balance, master, mute and late packet rejection passed\n";

    // Exercise the actual byte-oriented sink, including partial stereo frames.
    for(bool floating:{false,true}) {
        ui::Sound output(true,floating);
        output.publish(compile(song));
        CHECK(output.liveKeys.start(QCoreApplication::applicationFilePath(),dir.filePath("good"),2,binding,512));
        CHECK(output.liveKeys.note(60,100));
        std::array<char,8> bytes{};
        int width=floating?8:4;
        waitFor([&]{
            CHECK(output.read(bytes.data(),3)==3);
            CHECK(output.read(bytes.data()+3,width-3)==width-3);
            return std::any_of(bytes.begin(),bytes.end(),[](char c){return c!=0;});
        });
        if(floating) {
            std::array<float,2> pair{};
            std::memcpy(pair.data(),bytes.data(),8);
            CHECK(std::abs(pair[0]-.05f)<1.e-6f && std::abs(pair[1]-.025f)<1.e-6f);
        } else {
            std::array<int16_t,2> pair{};
            std::memcpy(pair.data(),bytes.data(),4);
            CHECK(pair[0]==quantize(.05f) && pair[1]==quantize(.025f));
        }
        output.stop();
        CHECK(output.read(bytes.data(),width)==width);
        CHECK(std::all_of(bytes.begin(),bytes.end(),[](char c){return c==0;}));
    }
    std::cout<<"Partial PCM16 and float32 stereo sink reads passed\n";

    // A real driver may ask for eight packets at once even though the
    // requested buffer was just one. Do not pad the last five with silence.
    CHECK(sound.configure({},256));
    std::array<float,2048*2> burst{};
    auto readBurst=[&]{
        CHECK(sound.read(reinterpret_cast<char*>(burst.data()),sizeof(burst))==qint64(sizeof(burst)));
    };
    readBurst();
    const auto before=live.missedPulls();
    start("burst");
    CHECK(live.note(60,100));
    waitFor([&]{return QFileInfo::exists(dir.filePath("burst.ready"));});
    readBurst();
    CHECK(live.missedPulls()==before);
    CHECK(std::all_of(burst.begin(),burst.end(),[](float v){return v>0.f;}));
    sound.stop();
    std::cout<<"256 requested, 2048 pulled: no missing VST3 frames\n";
}

void dexed(const QString& worker,const QString& bundle,const QString& project) {
    QTemporaryDir dir;
    CHECK(dir.isValid());
    auto path=dir.filePath("linked.ayaori");
    CHECK(QProcess::execute(worker,{"bind",project,"3",bundle,"auto",path})==0);
    auto song=readSong(QFileInfo(path).filesystemFilePath());
    auto binding=song.tracks[2].external.binding;
    ui::Sound sound(true,true);
    auto& live=sound.liveKeys;
    sound.publish(compile(song));
    CHECK(live.start(worker,bundle,2,binding,512));
    CHECK(live.note(60,105)); // queued during startup, never swallowed
    Block out;
    auto waitSound=[&]{
        waitFor([&]{
            if(live.state()==State::Failed)throw std::runtime_error(live.error().toStdString());
            pull(sound,out);return audible(out);
        });
    };
    waitSound();
    CHECK(live.state()==State::Ready && !sound.playing() && !sound.position());
    auto peak=*std::max_element(out.begin(),out.end());
    CHECK(live.note(60,0));
    for(int i=0;i<90;++i){
        QThread::msleep(4);
        pull(sound,out);
    }
    CHECK(!audible(out));
    CHECK(live.note(67,105));
    waitSound();
    CHECK(live.state()==State::Ready);
    sound.stop();
    pull(sound,out);CHECK(!audible(out));
    auto bad=std::make_shared<VstBinding>(*binding);
    bad->binarySha[0]=bad->binarySha[0]=='0'?'1':'0';
    CHECK(live.start(worker,bundle,2,bad,512));
    waitFor([&]{return live.state()==State::Failed;});
    pull(sound,out);CHECK(!audible(out));
    CHECK(live.start(worker,bundle,2,binding,512) && live.note(72,105));
    waitSound();
    sound.stop();
    std::cout<<"Persistent Dexed -> Sound::pull, initial peak="<<peak
             <<", release, reattack, held-stop, wrong digest, restart; "
             <<allocations<<" allocations, "<<frees<<" frees in audio pulls\n";
}
}
int main(int argc,char** argv) try {
    QCoreApplication app(argc,argv);
    auto args=app.arguments();
    if(args.value(1)=="live")return fixture(QFileInfo(args.at(4)).fileName());
    if(argc==4)dexed(args.at(1),args.at(2),args.at(3));
    else faults();
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
