// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QCursor>
#include <QPixmap>
namespace ui {
enum class Pointer { Pick, Pencil, Eraser, Move, Trim, Velocity, Listen, Seek, Point, Count };
QPixmap pointerArt(Pointer,double ratio);
QCursor pointer(Pointer,double ratio);
}
