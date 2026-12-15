// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "first_run_themes.hpp"
#include <QPixmap>

namespace ui {
struct StudioFinish {
    FirstRunTheme theme;
    QColor bed, floor, seam, grid, secondary, muted, key;
    bool light;
};
const StudioFinish& studioFinish(Theme value);
// GUI thread only. Re-light the existing pressed/latched/up artwork rather
// than stretching a single idle cap or flattening the edge and shadows.
QPixmap finishedHardware(const QString& resource);
}
