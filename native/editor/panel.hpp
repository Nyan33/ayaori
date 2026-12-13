// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "module.hpp"
#include <QWidget>
#include <functional>
#include <memory>

namespace ay {
// UI-thread controller. Keep the Module alive until all panels are gone.
// Never share this editing instance with the audio thread.
class AyPanel final : public QWidget {
public:
    explicit AyPanel(const Module& module,QWidget* parent=nullptr);
    ~AyPanel() override;
    using State=std::vector<uint8_t>;
    State state() const;
    bool restore(std::span<const uint8_t> bytes);
    void select(uint32_t lane);
    uint32_t lane() const;
    std::function<void(const State&)> changed;
    std::function<void(uint32_t midi,bool riff)> audition;
    std::function<void()> stop;
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
