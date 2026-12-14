// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QDialog>
#include <QVariant>

namespace ui::workflow {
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
