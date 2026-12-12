// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "src/devices/kinu.hpp"
#include <QMimeData>

namespace ui {
class KinuSourcePanel final : public QWidget {
    bool over=false;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void paintEvent(QPaintEvent*) override;
public:
    std::function<bool(const QMimeData&,bool)> accept;
    explicit KinuSourcePanel(QWidget* parent=nullptr):QWidget(parent){setAcceptDrops(true);}
};
class KinuRegion final : public QWidget {
    using Source=ayaori::devices::KinuSource;
    Source& current;
    Source before;
    QColor hue;
    int drag=-1;
    ayaori::SamplePtr visible;
    QVector<QPair<double,double>> peaks;
    QRect plot() const;
    int marker(int i) const;
    int markerAt(QPoint) const;
    void moveTo(int pixel);
    void updatePeaks();
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void hideEvent(QHideEvent*) override;
public:
    std::function<void()> begin,updateDraft;
    std::function<void(bool)> finish;
    explicit KinuRegion(Source& src,QColor color);
    bool cancelDrag();
};
QString keyLabel(int midi);
int wavKey(const QString& path);
} // namespace ui
