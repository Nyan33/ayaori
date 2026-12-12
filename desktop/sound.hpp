// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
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
    const T* acquire() noexcept {
        if(!retired.load()) {
            if(auto next=pending.exchange(nullptr)){
                retired.store(active);active=next;
            }
        }
        return active;
    }
};
class Sound final : public QIODevice {
    Mailbox<ayaori::Plan> plans;
    std::unique_ptr<QAudioSink> sink;
    bool testing=false, floating=false;
    std::atomic<int> seekTo{-1},cursor{0},note{-1},peak{0};
    std::atomic<bool> running{},repeat{true};
    int voice=-1,age=0;
    qint64 readData(char*,qint64) override;
    qint64 writeData(const char*,qint64) override{return -1;}
public:
    explicit Sound(bool test);
    ~Sound() override;
    bool isSequential() const override{return true;}
    qint64 bytesAvailable() const override{return 8192+QIODevice::bytesAvailable();}
    void publish(ayaori::Plan plan){plans.publish(std::move(plan));}
    void collect(){plans.collect();}
    void seek(int frame){seekTo.store(frame);}
    int position() const {auto at=seekTo.load();return at<0?cursor.load():at;}
    bool looping() const{return repeat.load();}
    bool playing() const{return running.load();}
    void loop(bool state){repeat.store(state);}
    int getPeak(){return peak.exchange(0);}
    bool start();
    void pause(){running.store(false);}
    void stop(){pause();seek(0);note.store(-2);}
    bool audition(int track,int pitch,int velocity);
    bool openOutput();
    void pull(float* stereo,int frames) noexcept;
};
}
