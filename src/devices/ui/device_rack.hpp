// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../player.hpp"
#include <QWidget>
#include <functional>
#include <memory>

class QMenu;

namespace ayaori::devices {

enum class Page { Instrument, Utility, Eq, Delay, Room, Dynamics, Limiter, Neptunia, Empty };

// Control-thread widget. State belongs to the host History, not this panel.
// Feed it meter snapshots from the UI thread, never the device callback.
class DeviceRack final : public QWidget {
public:
    explicit DeviceRack(QWidget* parent = nullptr);
    ~DeviceRack() override;
    void setSession(History* history, std::function<void()> changed);
    // Optional host navigation (e.g. Studio's spectrum toggle). Takes ownership.
    void addHeaderControl(QWidget*);
    // Studio separates the chain from the editors. A browser-style host
    // can keep the rack's default integrated presentation instead.
    void setInsertOpener(std::function<void(int bus,int slotId)>);
    // Supplement the built-in tools with effects from the Studio library.
    using InstalledEffects=std::function<void(QMenu*,int bus,int anchor,bool replace,int position)>;
    void setInstalledEffects(InstalledEffects);
    void setTouchRows(bool);
    void setSlotMenu(std::function<bool(int bus,int slotId,bool power,QPoint at,std::function<void()>)>);
    void setSlotCapture(std::function<std::function<void()>(int,int,bool,int)>);
    void setChainMonitor(QWidget*); // takes ownership
    // Show one insert with no bus browser. The host owns the single-slot
    // draft and commits its parameters atomically to the live slot.
    void bindPanel(History& draft,int bus,int slotId,std::function<void()> changed);
    bool cancelGesture();
    bool editing() const;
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
