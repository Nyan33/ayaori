// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "first_run_state.hpp"
#include "first_run_themes.hpp"
#include "controls.hpp"
#include <QDialog>
#include <QPushButton>
#include <QScrollArea>

namespace ui::setup {
QFont face(int pixels,bool bold=false,bool mono=false);
QLabel* copy(const QString& text,int pixels=15,bool bold=false);
void plate(QPainter& painter,QRectF area,QColor surface,int radius=13);

class Key final : public QPushButton {
    KeyFocus keyboard;
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent*) override;
public:
    Key(QString id,QString caption,G symbol=G::Count,bool primary=false);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    G symbol;
    bool primary=false, lamp=false;
    QString annotation, role;
    void asSwitch(bool checked);
};
class Finishes final : public QWidget {
    void resizeEvent(QResizeEvent*) override;
    int across=0;
    QList<QPushButton*> caps;
public:
    explicit Finishes(Theme initial,std::function<void(const FirstRunTheme&)> select);
};

// Single hardware chassis, used by setup and the later update approval.
class Shell : public QDialog {
    QPixmap card,rotor;
    QColor cardTone,cardAccent;
    QWidget *panel,*rail,*display;
    QBoxLayout *frame,*plateLayout;
    QLabel* brand;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
protected:
    QScrollArea* scroll;
    QWidget* content;
    QVBoxLayout* controls;
    QVBoxLayout* transfers;
    QHBoxLayout *header,*navigation;
    QLabel *title,*description,*status;
    Page page=Page::Welcome;
    const bool updater;
    void heading(Page next,QString text,QString body);
    void message(const QString&);
    explicit Shell(QWidget* parent,bool updater=false);
};
}
