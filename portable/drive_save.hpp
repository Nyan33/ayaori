// SPDX-License-Identifier: GPL-3.0-only
// Test driver for the real, modal Save New dialog (no test hooks in storage).
#pragma once
#include "dialog.hpp"
#include <QApplication>
#include <QTimer>
namespace ayaori::portable::test {
inline bool save(QDialog* dialog, const QString& expected, const QString& name,
                 const QString& alternate = {}, const QString& screenshot = {}) {
    if (!dialog || dialog->objectName() != "portableSave") return false;
    auto* entry = dialog->findChild<QLineEdit*>("presetName");
    auto* path = dialog->findChild<QLabel*>("presetLocation");
    auto* buttons = dialog->findChild<QDialogButtonBox*>();
    auto* choose = dialog->findChild<QPushButton*>("chooseDataFolder");
    if (!entry || !path || !buttons || !choose || !path->accessibleDescription().endsWith(QDir::toNativeSeparators(expected)))
        return false;
    if (!alternate.isEmpty()) {
        QObject guard; bool accepted = false;
        QTimer watchdog;
        QObject::connect(&watchdog,&QTimer::timeout,&guard,[&]{
            if(auto* box=qobject_cast<QDialog*>(QApplication::activeModalWidget()))box->reject();
        });
        watchdog.start(2000);
        QTimer::singleShot(0, &guard, [&] {
            auto* d = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            auto* input=d->findChild<QLineEdit*>("fileNameEdit");
            if(!input){d->reject();return;}
            input->setFocus();
            input->setText(alternate);
            QMetaObject::invokeMethod(d, "accept", Qt::DirectConnection);
            accepted = d->result() == QDialog::Accepted;
            if (!accepted) d->reject();
        });
        choose->click();
        if (!accepted || !path->accessibleDescription().contains(QDir::toNativeSeparators(alternate))) return false;
    }
    entry->setText(name);
    if (!screenshot.isEmpty() && !dialog->grab().save(screenshot)) return false;
    buttons->button(QDialogButtonBox::Save)->click();
    return dialog->result() == QDialog::Accepted;
}
} // namespace ayaori::portable::test
