// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include "samples.hpp"
#include "monitor.hpp"
#include "live_monitor.hpp"
#include "src/devices/meter_queue.hpp"
#include <QIODevice>
#include <QAudioSink>
#include <atomic>
#include <memory>

namespace ui {
// Single producer (UI), single consumer (audio pull). Producer replaces
// unconsumed snapshots and reclaims retired ones. A full retirement slot
// keeps the old plan running for one more block; never wait or free in pull.
template<class T> class Mailbox {
    static_assert(std::atomic<T*>::is_always_lock_free);
    std::atomic<T*> pending{},retired{};
    T* active=nullptr;
public:
    ~Mailbox(){ delete active;delete pending.load();collect(); }
    void collect(){delete retired.exchange(nullptr);}
    void publish(T value){
        collect();
        delete pending.exchange(new T(std::move(value)));
    }
    template<class Prepare> T* acquire(Prepare prepare) noexcept {
        if(!retired.load()) {
            if(auto next=pending.exchange(nullptr)){
                // Transfer compatible DSP buffers before the UI can reclaim
                // the old snapshot. No construction/destruction on this side.
                prepare(active,*next);
                retired.store(active);active=next;
            }
        }
        return active;
    }
    const T* acquire() noexcept {return acquire([](T*,T&){});}
};
class Sound final : public QIODevice {
    struct Live {
        ayaori::Plan plan;
        ayaori::devices::Player player;
        explicit Live(ayaori::Plan p):plan(std::move(p)),player(plan){}
    };
    Mailbox<Live> plans;
    std::unique_ptr<ayaori::devices::MeterQueue> levels=std::make_unique<ayaori::devices::MeterQueue>();
    struct Hit {ayaori::devices::Cue cue; unsigned id;};
    Mailbox<Hit> hits;
    unsigned nextHit{};
    std::atomic<unsigned> wantedHit{};
    struct Preview {ayaori::SamplePtr sample; unsigned serial;};
    Mailbox<Preview> previews;
    unsigned nextSerial=0,currentSerial=0;
    int previewAge=0;
    std::atomic<int> previewFrame{-1};
    std::atomic<bool> previewOn{};
    std::unique_ptr<QAudioSink> sink;
    bool testing=false, floating=false;
    std::array<char,8> fragment{};
    int pendingBytes=0;
    QByteArray outputId;
    int bufferFrames=1024;
    std::atomic<int> seekTo{-1},cursor{0},peak{0};
    std::atomic<bool> running{},repeat{true};
    int age=0;
    qint64 readData(char*,qint64) override;
    qint64 writeData(const char*,qint64) override{return -1;}
public:
    Monitor monitor;
    LiveMonitor liveKeys;
    explicit Sound(bool test,bool testFloat=false);
    ~Sound() override;
    bool isSequential() const override{return true;}
    qint64 bytesAvailable() const override{return 8192+QIODevice::bytesAvailable();}
    void publish(ayaori::Plan plan){plans.publish(Live(std::move(plan)));}
    void collect(){plans.collect();previews.collect();hits.collect();}
    ayaori::devices::Meters meters(){return levels->meters();}
    void seek(int frame){seekTo.store(frame);}
    int position() const {auto at=seekTo.load();return at<0?cursor.load():at;}
    bool looping() const{return repeat.load();}
    bool playing() const{return running.load();}
    void loop(bool state){repeat.store(state);}
    int getPeak(){return peak.exchange(0);}
    bool start();
    bool previewSample(ayaori::SamplePtr sample);
    void stopPreview(){previewOn.store(false);previewFrame.store(-1);}
    bool previewing() const{return previewOn.load();}
    int previewPosition() const{return previewFrame.load();}
    void pause(){running.store(false);}
    void stop(){liveKeys.stop();pause();stopPreview();seek(0);wantedHit.store(0);}
    bool audition(const ayaori::Song&,int track,int pitch,int velocity);
    bool openOutput();
    bool configure(QByteArray device,int frames);
    int requestedBuffer() const{return bufferFrames;}
    void pull(float* stereo,int frames) noexcept;
};
}
