// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"

namespace ayaori::devices::ui {

struct View {
    int bus = 2, band = 3, rate = Rate, tick{}, slotId{};
    Meters meters{};
    std::array<Meters::Bus, 180> trace{};
    size_t cursor{};
};

inline const std::array<QString,8> filterNames{
    "Off","Bell","Low shelf","High shelf","Low cut","High cut","Notch","Band-pass"
};
QString division(int ticks);

class Plot final : public QWidget {
public:
    bool cancelGesture();
    Plot(Page, Song&, View&, Edits, QWidget* parent = nullptr);
    std::function<void(int)> selectBand;
    QSize minimumSizeHint() const override {
        const int h=page==Page::Delay ? 100 : page==Page::Eq ? 105 : 115;
        return {220,h};
    }
    QSize sizeHint() const override { return {400,224}; }
private:
    Page page;
    Song& song;
    View& view;
    Edits edit;
    QRectF grid() const;
    QPointF node(int band) const;
    int nearest(QPointF point) const;
    int drag = -1;
    QPointF origin, start;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void eq(QPainter&);
    void delay(QPainter&);
    void room(QPainter&);
    void waveform(QPainter&);
    void dynamics(QPainter&);
    void meter(QPainter&);
};

} // namespace ayaori::devices::ui
