// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QElapsedTimer>
#include <QPixmap>
#include <functional>
#include <QTimer>
#include <QWidget>
#include "preferences.hpp"

namespace ui {
// Logical coordinates shared by the final splash frame and the setup header.
QRect setupMarkRect(QSize size);
void drawStartupCard(QPainter& painter,QSize size,const QPixmap& card,qreal travel=1.);

enum class StartupStage { Preferences, Workspace, Project };
class StartupSplash final : public QWidget {
public:
    explicit StartupSplash(bool reducedMotion);
    void advance(StartupStage next, bool openProject);
    void intoSetup(const QRect& screen, std::function<void()> finished);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QElapsedTimer clock;
    QTimer animation;
    QPixmap card,base,shuttle,warp,weft,light,darkLight;
    QString manrope,mono,label;
    bool reduced;
    qreal progress=0, expansion=0;
};

// One presentation sound per Studio launch. Not a song track, audio engine
// dependency, first-run scanner or readiness condition.
class StartupJingle final : public QObject {
public:
    explicit StartupJingle(QObject* parent);
    void start(const Preferences& options);
private:
    bool started=false;
};
}
