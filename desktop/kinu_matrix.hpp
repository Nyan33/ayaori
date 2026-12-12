// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "src/devices/kinu.hpp"
#include "src/devices/ui/controls.hpp"

class QComboBox;
class QSlider;
class QSpinBox;
namespace ui {
class KinuMatrix final : public QWidget {
    using Route=ayaori::devices::KinuRoute;
    using Patch=ayaori::devices::KinuPatch;
    Patch& patch;
    ayaori::devices::ui::Edits edits;
    std::array<ayaori::devices::ui::Dial*,ayaori::devices::KinuMacros> dials{};
    struct Widgets {
        QComboBox *source,*target;
        Button *power,*clear;
        QSlider* amount;
        QSpinBox* number;
    };
    std::array<Widgets,ayaori::devices::KinuRoutes> rows{};
    int dragging=-1;
    void change(int i,const std::function<void(Route&)>& edit);
    void makeSlot(QBoxLayout*,int i);
public:
    KinuMatrix(Patch&,ayaori::devices::ui::Edits);
    void refresh();
    bool cancelGesture();
};
} // namespace ui
