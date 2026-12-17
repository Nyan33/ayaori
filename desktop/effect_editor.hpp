// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "src/devices/player.hpp"
#include <QDialog>
#include <functional>
class QVBoxLayout;

namespace ui {
struct Window;
class CaptureBar;

// A modeless editor follows an instance, not the current mixer selection.
// Never retain addresses into the live chain: move/replace can change them.
class EffectEditor : public QDialog {
    bool retired=false;
    CaptureBar* capture=nullptr;
    const ayaori::devices::Fx kind;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void reject() override;
protected:
    Window& w;
    const int bus,id;
    EffectEditor(Window&,int bus,int id);
    ayaori::devices::Slot* live() const;
    void addCapture(QVBoxLayout*);
    bool captureDraft(const ayaori::devices::Parameters&);
    virtual void syncPanel()=0;
    virtual bool editing() const=0;
public:
    bool matches(int target,int slot) const {return bus==target && id==slot;}
    bool present() const {return live()!=nullptr;}
    virtual bool cancel()=0;
    virtual void meter(const ayaori::devices::Meters&)=0;
    // Return a deferred action so the rack can first roll back its live
    // mix preview. Capturing a gesture must not commit a second Undo item.
    std::function<void()> captureSlot(bool bypass,int amount);
    void armAutomation();
    void refresh();
    void retire();
};
EffectEditor* makeVoiceEditor(Window&,int target,int id);
} // namespace ui
