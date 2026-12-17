// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include <QScrollBar>
#include <QTimer>

namespace ayaori::devices::ui {

// Each row addresses a stable bus-local ID, not a pointer into an array that
// can be reordered by the host. A continuous gesture is one History edit.
class InsertList final : public QWidget {
public:
    static constexpr int Row=42;
    enum Part { Grip, Power, Name, Mix, Menu };
    bool cancelGesture();
    explicit InsertList(Edits, QWidget* parent=nullptr);
    void sync(FxBus* model,int id,int heightBudget);
    void reveal(int id);
    void showVacancies(Button* next,std::function<void(int,QPoint)> open);
    void touchRows(bool touch){rowSize=touch?44:34;}
    std::function<void(int,int)> moveToRow;
    QRect bounds(int id,Part part) const;
    // Arrow keys and the handle select a row. Only a deliberate name
    // click or Return invokes the optional host editor.
    std::function<void(int)> choose, activate, power, remove, duplicate;
    std::function<void(int,int)> reorder;
    std::function<void(int,QPoint)> menu;
    std::function<bool(int,bool,QPoint,std::function<void()>)> automation;
private:
    Edits edit;
    FxBus* bus{};
    int active{}, rows{}, first{}, held{}, initial{}, target=-1, hover=-1;
    Part dragging=Name;
    QPoint origin, last;
    QScrollBar* bar;
    std::array<Button*,MaxFx> vacant{};
    int rowSize=Row;
    void layoutVacancies();
    int position(int index) const;
    QTimer scroll;
    QPixmap dial,on,off,onDown,offDown;
    int right() const;
    int at(QPoint pos) const;
    int current() const;
    void single(int id,int percent);
    void exact(int id);
    void drop(bool apply);
    void trackMove(QPoint pos);
    void updateHover(QPoint pos);
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    bool event(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void leaveEvent(QEvent*) override;
};
}
