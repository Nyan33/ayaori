// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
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
    std::atomic<Plan*> pending{}, retired{};
    std::atomic<bool> closing{};
    std::atomic<int> seek{-1}, preview{-1};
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
        int index=0, pos=0, age=Rate, key=0;
        bool active=false;
        while (!closing && !failed) {
            if (!retired.load()) {
                if (auto* newest = pending.exchange(nullptr)) {
                    if (current && (current->clock.bpm!=newest->clock.bpm ||
                                    current->clock.boundaries!=newest->clock.boundaries))
                        pos = newest->clock.frame(current->clock.tick(pos));
                    retired.store(current); current = newest;
                    if (!active) position = current->clock.tick(pos);
                }
            }
            int dest = seek.exchange(-1);
            bool start = playing.load();
            if (active != start || dest >= 0) {
                waveOutReset(device);
                if (dest >= 0 && current) pos = current->clock.frame(dest);
                else if (!start && current) pos = current->clock.frame(position.load());
                active = start; age = Rate; position = current ? current->clock.tick(pos) : 0; peak = 0;
            }
            int hit = preview.exchange(-1);
            if (hit >= 0) { age = 0; key = hit; }
            auto& h = queue[index];
            if (!current || (h.dwFlags & WHDR_INQUEUE) || (!active && age >= Rate/5)) {
                Sleep(2); continue;
            }
            float block[N*2]{};
            if (active) {
                render(*current, pos, N, block, true);
                position = current->clock.tick((pos + current->frames - (Count-1)*N) % current->frames);
                pos = (pos+N) % current->frames;
            }
            if (age < Rate/5) {
                audition(key>>16, (key>>8)&255, key&255, age, N, block);
                age += N;
            }
            float level = 0;
            for (int i=0; i<N*2; ++i) {
                pcm[index][i] = quantize(block[i]);
                level = std::max(level,std::abs(block[i]));
            }
            peak = std::min(int(level*100),100);
            if (waveOutWrite(device,&h,sizeof h) != MMSYSERR_NOERROR) failed=true;
            index = (index+1)%Count;
        }
        waveOutReset(device);
        for (int i=0; i<prepared; ++i) waveOutUnprepareHeader(device,&queue[i],sizeof(WAVEHDR));
        waveOutClose(device);
    }
    Plan* current = nullptr; // worker-owned until join()
public:
    std::atomic<bool> playing{}, failed{};
    std::atomic<int> position{}, peak{};
    void publish(const Song& song) {
        delete retired.exchange(nullptr);
        delete pending.exchange(new Plan(compile(song)));
    }
    void open() { worker = std::thread([this]{run();}); }
    void stop() { playing = false; seek = 0; }
    void jump(int tick) { seek = tick; }
    void hit(int track, int pitch, int vel) { preview = (track<<16) | (pitch<<8) | vel; }
    ~Output() {
        closing = true;
        if (worker.joinable()) worker.join();
        delete current; delete retired.load(); delete pending.load();
    }
};
}
