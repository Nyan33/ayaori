// SPDX-License-Identifier: GPL-3.0-only
#include "../transport.hpp"
#include "../studies.hpp"
#include "check.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace {
thread_local bool watching = false;
thread_local long allocations = 0, frees = 0;
void* allocate(size_t n, size_t align = 0) {
    if (watching) ++allocations;
    n = std::max<size_t>(1,n);
    void* p;
    if (!align) p = std::malloc(n);
    else {
#ifdef _WIN32
        p = _aligned_malloc(n,align);
#else
        if (posix_memalign(&p,align,n)) p = nullptr;
#endif
    }
    if (!p) throw std::bad_alloc();
    return p;
}
void release(void* p, bool aligned = false) noexcept {
    if (watching && p) ++frees;
#ifdef _WIN32
    if (aligned) { _aligned_free(p); return; }
#else
    (void)aligned;
#endif
    std::free(p);
}
}
void* operator new(size_t n) { return allocate(n); }
void* operator new[](size_t n) { return allocate(n); }
void* operator new(size_t n, std::align_val_t a) { return allocate(n,size_t(a)); }
void* operator new[](size_t n, std::align_val_t a) { return allocate(n,size_t(a)); }
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    try { return allocate(n); } catch(...) { return nullptr; }
}
void* operator new[](size_t n, const std::nothrow_t&) noexcept {
    try { return allocate(n); } catch(...) { return nullptr; }
}
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, size_t) noexcept { release(p); }
void operator delete[](void* p, size_t) noexcept { release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p,true); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p,true); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { release(p,true); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { release(p,true); }

int main() {
    using namespace ayaori;
    using namespace ayaori::devices;
    auto s = studies();
    for (int t : {1,2}) {
        auto& n = s.tracks[t].clips[0].notes.front();
        n.slides.push_back({0,Step,n.pitch+3,-40,-75,99});
    }
    CHECK(s.create(Tempo) && s.create({Param::Gain,3}));
    s.automation[0].keys.back().value = 168;
    s.automation[1].keys.front().value = 20;
    for (auto& bus : s.rack.bus) {
        bus={};
        bus.add(Utility{true,false,-15});
        bus.add(Equalizer{true}).bands[3].gainDb10=10;
        bus.add(Reverb{true});
        bus.add(Compressor{true});
        for (int i=0;i<10;++i) bus.add(Delay{true,i%3==0,i%2==0,20+i*10,240,100,2,20});
        bus.add(Limiter{true});
    }
    Stream stream(s);
    Cue cue(s,2,70,95);
    std::array<float, 4096> scratch{};
    int chunks = 0;
    double sum = 0;
    const auto start = std::chrono::steady_clock::now();
    for (int frames : {64,128,256,511,2048}) {
        watching = true;
        int pos = 0;
        while (pos < Rate*3) {
            stream.render(pos, frames, scratch.data());
            if (pos < Rate/5) cue.add(pos, frames, scratch.data());
            sum += std::abs(scratch[0]);
            ++chunks;
            pos += frames;
        }
        stream.render(stream.plan.frames-31,frames,scratch.data(),true);
        stream.player.reset();
        stream.render(3424,frames,scratch.data());
        chunks += 2;
        watching = false;
    }
    Transport transport;
    transport.play();
    for (int revision=0;revision<24;++revision) {
        auto& lead=s.rack.bus[2];
        lead.firstOf<Delay>().feedback = 17 + revision;
        CHECK(lead.move(6,revision%2 ? 5 : 10));
        transport.publish(s);
        transport.hit(s,2,60+revision,70);
        watching = true;
        transport.render(scratch.data(),256);
        watching = false;
    }
    transport.collect();
    auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    CHECK(allocations == 0 && frees == 0 && std::isfinite(sum) && sum > .1);
    std::cout << chunks << " render calls, all four effect chains, ramp, seek, loop, cue, 24 live revisions: "
              << allocations << " C++ allocations, " << frees << " frees; "
              << elapsed << " s for 15 s offline (not device latency)\n";
}
