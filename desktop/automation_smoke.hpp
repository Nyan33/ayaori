// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "smoke_input.hpp"
#include "window.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>

namespace ui::workflow {
// Exercise a real Add point, including Cancel. A rejected edit deliberately
// keeps the modal open: fail the test there rather than waiting for CI.
inline bool addAutomationPoint(Window& w,int id,int bar,int value,bool accept=true){
    const auto* clip=w.song.clipById(id);
    const int tick=w.song.meter.tick({bar,1,0});
    if(!clip || tick<=clip->first || tick>=clip->end)return false;
    bool ok=false;
    QTimer guard;guard.setSingleShot(true);
    QObject::connect(&guard,&QTimer::timeout,&guard,[]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();
    });
    QTimer::singleShot(0,&guard,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* number=d->findChild<QSpinBox*>("bar");
        auto* amount=d->findChild<QSpinBox*>("value");
        auto* add=d->findChild<QPushButton*>("add");
        auto* points=d->findChild<QListWidget*>("points");
        auto* buttons=d->findChild<QDialogButtonBox*>();
        auto* finish=buttons?buttons->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel):nullptr;
        if(!number || !amount || !add || !points || !finish){d->reject();return;}
        const int before=points->count();
        number->setValue(bar);amount->setValue(value);add->click();
        if(points->count()!=before+1){d->reject();return;}
        finish->click();
        ok=!d->isVisible() && d->result()==(accept?QDialog::Accepted:QDialog::Rejected);
        if(!ok)d->reject();
    });
    guard.start(3000);
    sendMouse(w.arrange,w.arrange->automationRect(id).center(),QEvent::MouseButtonDblClick);
    return ok;
}
}
