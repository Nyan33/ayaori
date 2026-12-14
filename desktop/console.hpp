// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "window.hpp"
#include <QSlider>

namespace ui {
QString levelText(float value,int decimals=1);
// A control publishes temporary audio plans as it moves. The editable Song
// and Undo stack receive only the final value at the end of one gesture.
class ConsoleControl final:public QSlider {
    Window& w;
    int bus;
    bool balance;
    QPixmap art;
    std::optional<Song> before;
    int initial=0,origin=0,offset=0;
    bool automated=false;
    KeyFocus keyboard;
    bool event(QEvent*) override;
    Target target() const;
    int read(const Song&) const;
    void assign(Song&,int value);
    int railMargin() const;
    int capCentre(int value) const;
    void moveTo(int y,bool fine);
    void paintDial(QPainter&);
    void paintRail(QPainter&);
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void paintEvent(QPaintEvent*) override;
public:
    ConsoleControl(Window&,int bus,bool pan);
    bool cancel();
    void sync();
    QString display() const;
};
}
