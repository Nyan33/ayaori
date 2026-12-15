// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "update_service.hpp"
#include <functional>
class QWidget;

namespace ui {
struct Window;
class StartupSplash;
namespace setup {
// The smoke driver substitutes only directory selection and transfer I/O.
// It uses the real Studio window, menus and wizard.
struct Ports {
    std::function<QList<updates::Product>()> catalog;
    std::function<bool(QString,updates::Done)> check;
    std::function<bool(QStringList,QString,updates::Done,updates::Progress)> install;
    std::function<void()> cancel;
    std::function<QString(QWidget*,QString)> chooseDirectory;
};
void activate(Window& studio,StartupSplash& splash,
              bool reduced,std::function<void()> enter,Ports* fixtures=nullptr);
int smoke(const QString& dir);
}
}
