// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "device_rack.hpp"
#include <QAbstractButton>
#include <QPainter>
#include <QPixmap>
#include <QString>
#include <array>
#include <functional>

namespace ayaori::devices::ui {

inline const QColor panel("#24282e"), text("#eef0f3"), muted("#aab1bb"),
    amber("#ffb85a"), teal("#78cbb6"), blue("#83b9de"), lilac("#c1a6f1"),
    line("#414850"), recess("#191c20"), shadow("#111417"), steel("#333942");
inline const auto busColors=[] {
    std::array<QColor,BusCount> colors;
    const QColor tracks[]{blue,teal,lilac};
    for (int i=0;i<Master;++i) colors[i]=tracks[i%3];
    colors[Master]=amber;
    for(int i=FirstBus;i<BusCount;++i)colors[i]=teal;
    return colors;
}();
inline const auto busNames=[] {
    std::array<QString,BusCount> names{"Drums","Bass","Lead"};
    for (int i=3;i<Master;++i) names[i]=QString("Track %1").arg(i+1);
    names[Master]="Master";
    for(int i=FirstBus;i<BusCount;++i)names[i]=QString("Bus %1").arg(i-FirstBus+1);
    return names;
}();
// A standalone rack keeps its own graphite palette. Embedded in Studio,
// pick up the current theme and accent without changing the saved project.
QColor rackAccent();
QColor rackBase();
QFont type(int px, QFont::Weight weight = QFont::Normal, bool mono = false);
void label(QPainter&, QRectF, const QString&, QColor color = text, int px = 13,
           int alignment = Qt::AlignCenter, QFont::Weight weight = QFont::Normal,
           bool mono = false);
void well(QPainter&, QRectF);
void focusOutline(QPainter&, QWidget*);
double db(double amplitude);
QString signedDb(int tenths);
QString frequency(int hz);

struct Edits {
    std::function<void()> begin, paint, commit, cancel;
};

class Button final : public QAbstractButton {
public:
    enum Style { Key, Tab, Available, Power, Switch, Reset, Open, Audition, Stop, ArrowLeft, ArrowRight };
    Button(QString title, Style, QWidget* parent = nullptr);
    void light(bool on, bool current = false);
    QSize sizeHint() const override;
private:
    void paintEvent(QPaintEvent*) override;
    Style style;
    bool enabledLight{}, selected{};
    QPixmap onArt, offArt, onDownArt, offDownArt;
};

struct DialSpec {
    QString name;
    int low, high, normal;
    double scale = 1.;
    QString unit;
    bool log = false;
    std::function<QString(int)> format{};
    int step = 1;
};

class Dial final : public QWidget {
public:
    bool cancelGesture();
    Dial(int& value, DialSpec spec, Edits, QWidget* parent = nullptr);
    std::function<void(QPoint,std::function<void()>)> parameterMenu;
    QSize sizeHint() const override { return {110,136}; }
    QSize minimumSizeHint() const override { return {70,97}; }
private:
    int& value;
    DialSpec spec;
    Edits edit;
    QPixmap art;
    bool dragging = false;
    QPointF origin;
    double atStart{};
    double normalized(int x) const;
    int raw(double k) const;
    bool event(QEvent*) override;
    void set(int);
    void single(int);
    void exact();
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
};

class MiniMeter final : public QWidget {
public:
    explicit MiniMeter(QWidget* parent = nullptr);
    Meters::Bus levels;
private:
    void paintEvent(QPaintEvent*) override;
};

} // namespace ayaori::devices::ui
