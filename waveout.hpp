// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "src/devices/player.hpp"
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <thread>

namespace ayaori {
// The Win32 proof uses a single polling device worker. No device callbacks,
// locks, window messages or filesystem work occur in the block renderer.
// The UI owns creation and reclamation. A single-slot mailbox in each
// direction coalesces revisions if the UI has not yet retired the old one.
class Output {
    std::atomic<devices::Stream*> pending{}, retired{};
    std::atomic<devices::Cue*> pendingCue{}, retiredCue{};
    std::atomic<bool> closing{};
    std::atomic<int> seek{-1};
    std::thread worker;
    void run() {
        constexpr int N = 512, Count = 4;
        WAVEFORMATEX fmt{WAVE_FORMAT_PCM,2,Rate,Rate*4,4,16,0};
        HWAVEOUT device{};
        if (waveOutOpen(&device,WAVE_MAPPER,&fmt,0,0,CALLBACK_NULL) != MMSYSERR_NOERROR) {
            failed = true; return;
        }
        WAVEHDR queue[Count]{};
        int16_t pcm[Count][N*2]{};
        int prepared = 0;
        for (auto& h : queue) {
            h.lpData = reinterpret_cast<char*>(pcm[prepared]);
            h.dwBufferLength = N*4;
            if (waveOutPrepareHeader(device,&h,sizeof h) != MMSYSERR_NOERROR) { failed=true; break; }
            ++prepared;
        }
        int index=0, pos=0, age=Rate;
        bool active=false;
        while (!closing && !failed) {
            if (!retired.load()) {
                if (auto* newest = pending.exchange(nullptr)) {
                    if (current && (current->plan.clock.bpm!=newest->plan.clock.bpm ||
                                    current->plan.clock.boundaries!=newest->plan.clock.boundaries))
                        pos = newest->plan.clock.frame(current->plan.clock.tick(pos));
                    retired.store(current); current = newest;
                    if (!active) position = current->plan.clock.tick(pos);
                }
            }
            int dest = seek.exchange(-1);
            bool start = playing.load();
            if (active != start || dest >= 0) {
                waveOutReset(device);
                if (current) current->player.reset();
                if (dest >= 0 && current) pos = current->plan.clock.frame(dest);
                else if (!start && current) pos = current->plan.clock.frame(position.load());
                active = start; age = Rate; position = current ? current->plan.clock.tick(pos) : 0; peak = 0;
            }
            if (!retiredCue.load()) {
                if (auto* newest = pendingCue.exchange(nullptr)) {
                    retiredCue.store(cue);
                    cue = newest; age = 0;
                }
            }
            auto& h = queue[index];
            if (!current || (h.dwFlags & WHDR_INQUEUE) || (!active && age >= Rate/5)) {
                Sleep(2); continue;
            }
            float block[N*2]{};
            if (active) {
                current->render(pos, N, block, true);
                position = current->plan.clock.tick((pos + current->plan.frames - (Count-1)*N) % current->plan.frames);
                pos = (pos+N) % current->plan.frames;
            }
            if (age < Rate/5) {
                if (cue) cue->add(age, N, block);
                age += N;
            }
            float level = 0;
            for (int i=0; i<N*2; ++i) {
                pcm[index][i] = quantize(block[i]);
                level = std::max(level,std::abs(block[i]));
            }
            peak = int(std::min(level,1.f)*100);
            if (waveOutWrite(device,&h,sizeof h) != MMSYSERR_NOERROR) failed=true;
            index = (index+1)%Count;
        }
        waveOutReset(device);
        for (int i=0; i<prepared; ++i) waveOutUnprepareHeader(device,&queue[i],sizeof(WAVEHDR));
        waveOutClose(device);
    }
    devices::Stream* current = nullptr; // worker-owned until join()
    devices::Cue* cue = nullptr;
public:
    std::atomic<bool> playing{}, failed{};
    std::atomic<int> position{}, peak{};
    void publish(const Song& song) {
        delete retired.exchange(nullptr);
        delete pending.exchange(new devices::Stream(song));
    }
    void open() { worker = std::thread([this]{run();}); }
    void stop() { playing = false; seek = 0; }
    void jump(int tick) { seek = tick; }
    void hit(const Song& song, int track, int pitch, int vel) {
        delete retiredCue.exchange(nullptr);
        delete pendingCue.exchange(new devices::Cue(song,track,pitch,vel));
    }
    ~Output() {
        closing = true;
        if (worker.joinable()) worker.join();
        delete current; delete retired.load(); delete pending.load();
        delete cue; delete retiredCue.load(); delete pendingCue.load();
    }
};
}
