// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "monitor.hpp"
#include "src/devices/state.hpp"
#include <QWidget>
#include <array>

namespace ui {
class Analyzer final:public QWidget{
    static constexpr int N=4096;
    std::array<float,N> l{},r{};
    std::array<double,N/2> energy{};
    int index=0,frames=0;
    int bus=ayaori::devices::Master;
    float rms[2]{},peak[2]{};
    bool dirty=false;
    void calculate();
    void spectrum(QPainter&,QRect);
    void scope(QPainter&,QRect);
    void paintEvent(QPaintEvent*)override;
public:
    bool hold=false;
    int scopeFrames=2048;
    Analyzer();
    void select(int track);
    void feed(const Monitor::Packet&);
    void reset();
    void refresh();
};
}
