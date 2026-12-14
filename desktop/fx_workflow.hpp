// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "smoke_input.hpp"
#include <QDialog>
#include <QMenu>
#include <QVariant>

namespace ui::workflow {
inline bool selectMixerTool(const QString& keyName){
    auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
    if(!menu || menu->objectName()!="mixerTools" || menu->findChild<QAction*>("add_neptunia"))return false;
    auto* action=menu->findChild<QAction*>("add_"+keyName);
    if(!action || !action->isEnabled())return false;
    menu->setActiveAction(action);
    key(*menu,Qt::Key_Return);pump();
    return !QApplication::activePopupWidget();
}
inline QDialog* effectDialog(QWidget& window,int bus,int id){
    QDialog* found=nullptr;
    for(auto* candidate:window.findChildren<QDialog*>(QString(),Qt::FindDirectChildrenOnly)){
        if(candidate->isVisible() && candidate->property("fxBus").toInt()==bus &&
           candidate->property("fxSlotId").toInt()==id){
            if(found)return nullptr; // a second live window also fails the test
            found=candidate;
        }
    }
    return found;
}
} // namespace ui::workflow
