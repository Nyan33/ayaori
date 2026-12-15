// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "preferences.hpp"
#include <QColor>
#include <QList>

namespace ui {
struct FirstRunTheme {
    Theme value;
    QString id, name;
    QColor chassis, surface, accent, text;
};
// The values are persistent preference IDs, not indexes into the six choices.
const QList<FirstRunTheme>& firstRunThemes();
}
