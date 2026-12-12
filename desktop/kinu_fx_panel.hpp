// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "src/devices/kinu.hpp"
#include "src/devices/ui/controls.hpp"

class QListWidget;
class QStackedWidget;
class QComboBox;
class QPushButton;
namespace ui {
class KinuFxPanel final:public QWidget {
    using Sound=ayaori::devices::KinuPatch;
    using Insert=ayaori::devices::KinuInsert;
    using Chain=ayaori::devices::KinuFx;
    using Edits=ayaori::devices::ui::Edits;
    Sound& patch;
    Edits edits;
    QListWidget* order=nullptr;
    QComboBox* catalog=nullptr;
    Button *power=nullptr,*add=nullptr,*remove=nullptr;
    QToolButton *up=nullptr,*down=nullptr;
    QLabel *title=nullptr,*count=nullptr,*empty=nullptr;
    class Probe;
    Probe* probe=nullptr;
    QStackedWidget *pages=nullptr;
    QWidget* inspector=nullptr;
    QVector<ayaori::devices::ui::Dial*> knobs;
    // Each dial stays bound to its own type's units even when hidden or
    // ending an edit as its page becomes inactive.
    std::array<Insert,std::size(ayaori::devices::KinuFxTypes)> drafts{};
    int selected=0;
    bool pending=false;
    void change(const std::function<void(Chain&)>&);
    void moveSelected(int delta);
    void prepareKnobs();
    void updateDraft(int typeIndex);
public:
    KinuFxPanel(Sound&,Edits);
    void refresh();
    bool cancelGesture();
};
} // namespace ui
