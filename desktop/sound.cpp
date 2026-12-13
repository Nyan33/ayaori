// SPDX-License-Identifier: GPL-3.0-only
#include "sound.hpp"
#include <QMediaDevices>
#include <QAudioDevice>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace ui {
using namespace ayaori;
Sound::Sound(bool test,bool testFloat):testing(test),floating(test&&testFloat){open(QIODevice::ReadOnly|QIODevice::Unbuffered);}
Sound::~Sound(){if(sink)sink->stop();sink.reset();close();}
bool Sound::configure(QByteArray device,int frames){
    if(device==outputId && frames==bufferFrames)return false;
    liveKeys.stop();pause();stopPreview();wantedHit.store(0);
    if(sink){sink->stop();sink.reset();}
    pendingBytes=0;
    outputId=std::move(device);bufferFrames=frames;return true;
}
bool Sound::openOutput(){
    if(testing)return true;
    if(sink && sink->state()!=QAudio::StoppedState)return true;
    if(sink){sink->stop();sink.reset();}
    pendingBytes=0;
    auto device=QMediaDevices::defaultAudioOutput();
    if(!outputId.isEmpty()){
        device=QAudioDevice{};
        for(const auto& candidate:QMediaDevices::audioOutputs())
            if(candidate.id()==outputId){device=candidate;break;}
    }
    if(device.isNull())return false;
    QAudioFormat f;
    f.setSampleRate(Rate);f.setChannelCount(2);f.setSampleFormat(QAudioFormat::Int16);
    if(!device.isFormatSupported(f))f.setSampleFormat(QAudioFormat::Float);
    if(!device.isFormatSupported(f))return false;
    floating=f.sampleFormat()==QAudioFormat::Float;
    sink=std::make_unique<QAudioSink>(device,f);
    connect(sink.get(),&QAudioSink::stateChanged,this,[this,device=sink.get()](QAudio::State state){
        if(state==QAudio::StoppedState && sink.get()==device && device->error()!=QAudio::NoError)
            liveKeys.stop();
    },Qt::QueuedConnection);
    sink->setBufferSize(f.bytesForFrames(bufferFrames));
    sink->start(this);
    if(sink->state()==QAudio::StoppedState){sink.reset();return false;}
    return true;
}
bool Sound::start(){if(!openOutput())return false;running.store(true);return true;}
bool Sound::audition(const Song& song,int track,int pitch,int velocity){
    if(track<0 || track>=3 || song.tracks[track].external.binding || !openOutput())return false;
    if(++nextHit==0)++nextHit;
    hits.publish({devices::Cue(song,track,pitch,velocity),nextHit});
    wantedHit.store(nextHit);return true;
}
bool Sound::previewSample(SamplePtr sample) {
    if(!sample || !sample->valid() || !openOutput())return false;
    previews.publish({std::move(sample),++nextSerial});
    previewFrame.store(0);previewOn.store(true);
    return true;
}
void Sound::pull(float* out,int frames) noexcept {
    if(frames<=0)return;
    const int seek=seekTo.exchange(-1);
    int pos=seek<0?cursor.load():seek;
    auto* now=plans.acquire([&](Live* old,Live& next) noexcept {
        if(old && seek<0)next.player.continueFrom(old->player,pos);
    });
    if(now && seek>=0)now->player.reset();
    if(now && running.load()){
        bool looping=repeat.load();
        const int focus=monitor.focus.load(std::memory_order_relaxed);
        if(focus>=0){
            float stems[3][Monitor::Block*2];
            std::array<float*,3> taps{stems[0],stems[1],stems[2]};
            for(int offset=0;offset<frames;offset+=Monitor::Block){
                int n=std::min(Monitor::Block,frames-offset);
                // The analyzer and the mixer see the very same wet samples
                // destined for the sink. Never run a second effects chain.
                now->player.render(now->plan,pos+offset,n,out+offset*2,looping,taps);
                levels->post(now->player.meters());
                monitor.push(focus,{stems[0],stems[1],stems[2],out+offset*2},n);
            }
        }else now->player.render(now->plan,pos,frames,out,looping);
        const auto end=int64_t(pos)+frames;
        if(!looping && end>=now->plan.frames){pos=now->plan.frames;running.store(false);}
        else pos=int(end%now->plan.frames);
    }else std::fill_n(out,2*frames,0.f);
    cursor.store(pos);
    auto* hit=hits.acquire([this](Hit*,Hit&) noexcept {age=0;});
    if(hit && hit->id==wantedHit.load() && age<Rate/5){
        hit->cue.add(age,frames,out);
        age+=std::min(frames,Rate/5-age);
    }
    auto preview=previews.acquire();
    if(preview && previewOn.load()){
        if(currentSerial!=preview->serial){currentSerial=preview->serial;previewAge=0;}
        auto& sample=*preview->sample;
        for(int i=0;i<frames;++i){
            double source=double(previewAge++)*sample.rate/Rate;
            if(source>=sample.frames()){stopPreview();break;}
            out[2*i]+=sample.at(source,0)*.62f;
            out[2*i+1]+=sample.at(source,1)*.62f;
        }
        if(previewOn.load())previewFrame.store(previewAge);
    }
    liveKeys.mix(out,frames,now?&now->plan:nullptr);
    float top=0.f;
    for(int i=0;i<frames*2;++i)top=std::max(top,std::abs(out[i]));
    int value=int(std::min(top,2.f)*10000);
    if(value>peak.load())peak.store(value);
}
qint64 Sound::readData(char* bytes,qint64 count) {
    constexpr int block=512;
    float stereo[block*2];
    int16_t pcm[block*2];
    int width=floating ? 8 : 4;
    if(count<=0)return 0;
    const auto requested=count;
    // QIODevice requests bytes; not every backend read ends on a stereo
    // frame. Retain the last partial frame instead of dropping or replaying it.
    if(pendingBytes){
        int n=int(std::min<qint64>(pendingBytes,count));
        std::memcpy(bytes,fragment.data()+width-pendingBytes,n);
        bytes+=n;count-=n;pendingBytes-=n;
    }
    while(count>0){
        int bytesNow=int(std::min<qint64>(count,block*width));
        int n=(bytesNow+width-1)/width;
        pull(stereo,n);
        const char* data;
        if(floating){
            for(int i=0;i<n*2;++i)stereo[i]=std::clamp(stereo[i],-1.f,1.f);
            data=reinterpret_cast<const char*>(stereo);
        }else{
            for(int i=0;i<n*2;++i)pcm[i]=quantize(stereo[i]);
            data=reinterpret_cast<const char*>(pcm);
        }
        std::memcpy(bytes,data,bytesNow);
        pendingBytes=n*width-bytesNow;
        if(pendingBytes)std::memcpy(fragment.data()+width-pendingBytes,data+bytesNow,pendingBytes);
        count-=bytesNow;bytes+=bytesNow;
    }
    return requested;
}
}
