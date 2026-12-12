// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../player.hpp"
#include <QWidget>
#include <functional>
#include <memory>

namespace ayaori::devices {

enum class Page { Instrument, Utility, Eq, Delay, Room, Dynamics, Limiter, Empty };

// Control-thread widget. State belongs to the host History, not this panel.
// Feed it meter snapshots from the UI thread, never the device callback.
class DeviceRack final : public QWidget {
public:
    explicit DeviceRack(QWidget* parent = nullptr);
    ~DeviceRack() override;
    void setSession(History* history, std::function<void()> changed);
    // Optional host navigation (e.g. Studio's spectrum toggle). Takes ownership.
    void addHeaderControl(QWidget*);
    bool cancelGesture();
    // A standalone rack keeps its native catalog. A host may provide a common
    // browser instead, including insert-before and replace by stable slot ID.
    void setSynthEditor(std::function<void(int bus)>);
    void setCatalog(std::function<void(bool effects,int bus,int anchor,bool replace)>);
    void setPreview(std::function<void()> preview);
    void setAudition(std::function<void(int track, int pitch, int velocity)> hit);
    void selectBus(int bus);
    void showDevice(Page page);
    bool selectInsert(int stableId);
    int selectedInsert() const noexcept;
    void setMeters(const Meters&);
    void setSampleRate(int sampleRate);
    void setPlayhead(int tick);
    void refresh();
    int selectedBus() const noexcept;
    Page selectedPage() const noexcept;
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    struct Private;
    std::unique_ptr<Private> d;
};
} // namespace ayaori::devices
