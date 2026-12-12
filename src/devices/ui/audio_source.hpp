// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../transport.hpp"
#include <QAudioFormat>
#include <QIODevice>
#include <array>
#include <cstring>

namespace ayaori::devices::ui {

// Qt owns the output backend. This adapter does no disk I/O, allocation,
// locking, or calls to widgets. Keep even a partial stereo frame in order
// when a backend asks for a byte count not aligned to the sample format.
class AudioSource final : public QIODevice {
    const bool fp;
    const int stride;
    std::array<char,8> tail{};
    int pending{};
public:
    Transport transport;
    AudioSource(int hz, QAudioFormat::SampleFormat format)
        : fp(format == QAudioFormat::Float), stride(fp ? 8 : 4), transport(hz) {
        open(QIODevice::ReadOnly | QIODevice::Unbuffered);
    }
    bool isSequential() const override { return true; }
    qint64 bytesAvailable() const override { return 4096*stride + QIODevice::bytesAvailable(); }

private:
    qint64 writeData(const char*,qint64) override { return -1; }
    qint64 readData(char* dest, qint64 bytes) override {
        const qint64 wanted = bytes;
        if (pending && bytes>0) {
            const int copied = int(std::min<qint64>(pending,bytes));
            std::memcpy(dest,tail.data()+stride-pending,size_t(copied));
            pending-=copied;
            dest+=copied;
            bytes-=copied;
        }
        while (bytes>0) {
            const int n = int(std::min<qint64>(bytes,Block*stride));
            const int frames = (n+stride-1)/stride;
            std::array<float,Block*2> audio;
            std::array<int16_t,Block*2> pcm;
            transport.render(audio.data(),frames);
            if (fp) {
                for (int i=0;i<2*frames;++i) audio[i]=std::clamp(audio[i],-1.f,1.f);
            } else {
                for (int i=0;i<2*frames;++i) pcm[i]=quantize(audio[i]);
            }
            const auto* src = fp ? reinterpret_cast<const char*>(audio.data())
                                 : reinterpret_cast<const char*>(pcm.data());
            std::memcpy(dest,src,size_t(n));
            pending=frames*stride-n;
            if (pending) std::memcpy(tail.data()+stride-pending,src+n,size_t(pending));
            bytes-=n;
            dest+=n;
        }
        return wanted;
    }
};
} // namespace ayaori::devices::ui
