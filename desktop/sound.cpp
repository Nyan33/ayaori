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
    pendingBytes=0;load.idle();liveKeys.resetPeriod();
    outputId=std::move(device);bufferFrames=frames;return true;
}
bool Sound::openOutput(){
    if(testing)return true;
    if(sink && sink->state()!=QAudio::StoppedState)return true;
    if(sink){sink->stop();sink.reset();}
    pendingBytes=0;load.idle();liveKeys.resetPeriod();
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
        if(state==QAudio::StoppedState && sink.get()==device && device->error()!=QAudio::NoError){
            liveKeys.stop();stopPreview();
        }
    },Qt::QueuedConnection);
    sink->setBufferSize(f.bytesForFrames(bufferFrames));
    sink->start(this);
    if(sink->state()==QAudio::StoppedState){sink.reset();return false;}
    return true;
}
bool Sound::start(){if(!openOutput())return false;running.store(true);return true;}
bool Sound::audition(const Song& song,int track,int pitch,int velocity){
    if(track<0 || track>=devices::Master || !song.tracks[track].active || song.tracks[track].external.binding || song.tracks[track].ay.binding)return false;
    if(song.rack.instruments[track].midiPort){stopAudition();return true;} // no preview voice, even when bypassed
    if(!openOutput())return false;
    if(++nextHit==0)++nextHit;
    hits.publish({devices::Cue(song,track,pitch,velocity),nextHit});
    wantedHit.store(nextHit);return true;
}
bool Sound::previewSample(SamplePtr sample) {
    if(!sample || !sample->valid() || !openOutput())return false;
    ayKeys.stop();
    previewEpoch.fetch_add(1,std::memory_order_relaxed);
    if(++nextSerial==0)++nextSerial;
    previews.publish({std::move(sample),nextSerial});
    previewFrame.store(0);previewWanted.store(nextSerial);
    return true;
}
bool Sound::previewClip(AudioPlaybackPtr clip,bool repeat){
    if(!clip || !audioRange(*clip).valid() || !openOutput())return false;
    ayKeys.stop();
    previewEpoch.fetch_add(1,std::memory_order_relaxed);
    if(++nextSerial==0)++nextSerial;
    previews.publish({{},nextSerial,std::move(clip),repeat});
    previewFrame.store(0);previewWanted.store(nextSerial);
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
    processing=now && running.load();
    if(processing){
        const auto& plan=now->plan;
        const bool looping=repeat.load();
        const bool ticking=clickOn.load(std::memory_order_relaxed);
        const int focus=monitor.focus.load(std::memory_order_relaxed);
        const auto bounds=plan.range(looping);
        const int first=bounds.first,limit=bounds.end;
        if(looping && (pos<first || pos>=limit))pos=first;
        // Submit only contiguous song spans, even if a tempo ramp places a
        // cycle edge in the middle of a sink buffer. The same segmentation
        // feeds the monitor and the speakers, so they cannot drift apart.
        // Prime only as much as this request can afford. Silence does not
        // advance the visible song clock; priming after a seek is bounded.
        int offset=now->player.prime(plan,pos,frames,looping);
        std::fill_n(out,2*offset,0.f);
        while(offset<frames && pos<limit){
            int n=std::min(frames-offset,limit-pos);
            auto* audio=out+offset*2;
            if(focus>=0){
                n=std::min(n,Monitor::Block);
                std::array<float*,devices::Master> taps{};
                std::array<const float*,Monitor::Buses> meters{};
                for(int t=0;t<devices::Master;++t){
                    taps[t]=(*stems)[t].data();
                    meters[t]=taps[t];
                }
                std::array<float*,devices::MaxBuses> groups{};
                for(int t=devices::FirstBus;t<devices::BusCount;++t)if(plan.rack.routing.exists(t)){
                    groups[t-devices::FirstBus]=(*stems)[t].data();
                    meters[t]=groups[t-devices::FirstBus];
                }
                meters[devices::Master]=audio;
                now->player.render(plan,pos,n,audio,looping,taps,groups);
                levels->post(now->player.meters());
                monitor.push(focus,meters,n);
            }else{
                now->player.render(plan,pos,n,audio,looping);
                if(editorMetersWanted.load(std::memory_order_relaxed))levels->post(now->player.meters());
            }
            // Speakers only: no Master/insert metering, waveform capture,
            // recording tap or exported project signal includes this click.
            if(ticking)click.mix(plan.clock,now->meter,pos,n,audio);
            offset+=n;pos+=n;
            if(looping && pos==limit)pos=first;
        }
        if(!looping && pos>=limit){pos=limit;running.store(false);}
        if(offset<frames)std::fill_n(out+offset*2,(frames-offset)*2,0.f);
    }else std::fill_n(out,2*frames,0.f);
    cursor.store(pos);
    auto* hit=hits.acquire([this](Hit*,Hit&) noexcept {age=0;});
    if(hit && hit->id==wantedHit.load() && age<Rate/5){
        processing=true;
        hit->cue.add(age,frames,out);
        age+=std::min(frames,Rate/5-age);
    }
    auto preview=previews.acquire();
    if(preview && previewWanted.load()==preview->serial){
        const auto done=[&]{
            // The final sample of an old preview must not cancel a newer
            // request published while this block was being rendered.
            auto serial=preview->serial;
            if(previewWanted.compare_exchange_strong(serial,0))
                previewEpoch.fetch_add(1,std::memory_order_relaxed);
        };
        processing=true;
        if(currentSerial!=preview->serial){currentSerial=preview->serial;previewAge=0;}
        if(preview->clip){
            const auto& clip=*preview->clip;
            const auto span=audioRange(clip);
            const int duration=span.end-span.first;
            std::array<float,256> block;
            for(int i=0;i<frames;){
                const int n=std::min({128,frames-i,duration-previewAge});
                readAudio(clip,span.first+previewAge,n,block.data());
                for(int j=0;j<2*n;++j)out[2*i+j]+=block[j];
                i+=n;previewAge+=n;
                if(previewAge==duration){
                    if(!preview->repeat){done();break;}
                    previewAge=0;
                }
            }
        }else{
            auto& sample=*preview->sample;
            for(int i=0;i<frames;++i){
                double source=double(previewAge++)*sample.rate/Rate;
                if(source>=sample.frames()){done();break;}
                out[2*i]+=sample.at(source,0)*.62f;
                out[2*i+1]+=sample.at(source,1)*.62f;
            }
        }
        if(previewWanted.load()==preview->serial)previewFrame.store(previewAge);
    }
    if(liveKeys.mix(out,frames,now?&now->plan:nullptr,now?now->monitorGraph.get():nullptr,pos)>0)processing=true;
    if(ayKeys.mix(out,frames,now?&now->plan:nullptr,now?now->monitorGraph.get():nullptr,pos))processing=true;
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
    liveKeys.observeRequest(int(std::min<qint64>(4096,(count-1)/width+1)));
    // The device request is the deadline. Account for all 512-frame
    // chunks, sample conversion and copies once, not as separate calls.
    const auto started=AudioLoad::now();
    bool active=false;
    int rendered=0;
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
        rendered+=n;active|=processing;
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
    // A read satisfied solely from the pending fragment did no DSP.
    if(rendered){
        if(active)load.submit(started,AudioLoad::now(),rendered,Rate);
        else load.idle();
    }
    return requested;
}
}
