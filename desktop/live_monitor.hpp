// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "live_ring.hpp"
#include "vst_binding.hpp"
#include <QString>

namespace ayaori { struct Plan; namespace devices { class Player; } }

namespace ui {
// All control methods are UI-only. mix() is the only audio-thread entry:
// it reads the ring and never touches the worker, Qt, or job state.
class LiveMonitor {
public:
    enum class State { Off, Starting, Ready, Failed };
    LiveMonitor();
    ~LiveMonitor();
    bool start(const QString& worker,const QString& bundle,int track,
               std::shared_ptr<const ayaori::VstBinding> binding,int bufferFrames);
    void stop();
    bool note(int key,int velocity);
    void observeRequest(int frames) noexcept {ring.observeRequest(frames);}
    void resetPeriod() noexcept {ring.resetPeriod();}
    State state() const;
    QString error() const;
    unsigned missedPulls() const noexcept { return ring.misses(); }
    unsigned lateBlocks() const noexcept { return ring.expired(); }
    int mix(float* out,int frames,const ayaori::Plan* plan,
            ayaori::devices::Player* graph=nullptr,int position=0) noexcept;
private:
    struct Control;
    LiveRing ring;
    std::unique_ptr<Control> control;
};
}
