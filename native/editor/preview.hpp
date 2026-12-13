// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "midi.hpp"
#include "song.hpp"
#include <QIODevice>
#include <cstring>

namespace ay {
class Preview final:public QIODevice {
    static constexpr uint32_t rate=48000;
    uint32_t position=0,end=0;
    std::unique_ptr<NativeSource> synth;
    std::unique_ptr<SongRender> arrangement;
    float samples[2*AY_MAX_BLOCK]{};
    char pcm[4*AY_MAX_BLOCK]{};
    qint64 from=0,to=0;
public:
    Preview(const Module& m,std::span<const uint8_t> state,uint32_t lane,uint32_t key,bool riff) {
        Score score;
        if(!riff) {
            score.note(lane,float(key),.91f,0,20300);
            end=30000;
        } else {
            const int shape[]={0,7,12,10,7,3,7,10};
            const int pads[]={0,6,2,6,4,0,2,6};
            bool kit=m.api->lane_count==5 && lane==4;
            for(unsigned i=0;i<8;i++) {
                auto first=i*9600;
                score.note(lane,float(key+(kit?pads[i]:shape[i])),i%2?.72f:1.f,first,first+8120);
            }
            end=86400;
        }
        synth=std::make_unique<NativeSource>(m,rate,std::move(score),state);
        open(QIODevice::ReadOnly|QIODevice::Unbuffered);
    }
    Preview(const Module& m,std::span<const uint8_t> state,uint32_t lane,const ayaori::Song& song,int track) {
        arrangement=std::make_unique<SongRender>(m,song,track,lane,rate,state);
        end=arrangement->length();
        open(QIODevice::ReadOnly|QIODevice::Unbuffered);
    }
    Preview(const Module& m,std::span<const uint8_t> state,Performance performance) {
        synth=std::make_unique<NativeSource>(m,rate,std::move(performance.score),state);
        end=performance.frames;
        open(QIODevice::ReadOnly|QIODevice::Unbuffered);
    }
    bool isSequential() const override {return true;}
    qint64 bytesAvailable() const override {return qint64(end-position)*4+to-from;}
    qint64 writeData(const char*,qint64) override {return -1;}
    qint64 readData(char* output,qint64 requested) override {
        qint64 done=0;
        while(done<requested) {
            if(from==to) {
                if(position==end)break;
                auto n=std::min(end-position,AY_MAX_BLOCK);
                auto rc=synth?synth->render(samples,n):arrangement->render(samples,n);
                if(rc!=AY_OK){position=end;return done?done:-1;}
                for(uint32_t i=0;i<n*2;i++) {
                    int16_t v=int16_t(std::lround(32767.f*std::clamp(samples[i],-1.f,1.f)));
                    std::memcpy(&pcm[i*2],&v,2);
                }
                position+=n;from=0;to=n*4;
            }
            qint64 count=std::min(to-from,requested-done);
            std::memcpy(output+done,pcm+from,size_t(count));from+=count;done+=count;
        }
        return done;
    }
};
}
