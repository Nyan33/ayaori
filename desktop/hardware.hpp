// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "studio_finish.hpp"
#include <QPainter>
#include <QPixmap>
#include <QApplication>
#include <QPalette>

// Qt GUI thread only. The caller owns text, arrow, current-item mark, focus,
// accessible name and hot/pressed/checked state. No labels baked into art.
namespace ui::hardware {
namespace detail {
inline void plate(QPainter& painter, QRect bounds, const char* file, int left, int top,
                  int right, int bottom, bool hover, bool enabled, bool rtl=false) {
    if (bounds.isEmpty()) return;
    const auto name=QString::fromLatin1(file);
    const auto path=QStringLiteral(":/ayaori/hardware/")+name;
    const QPixmap art=finishedHardware(path);
    painter.save();
    painter.setClipRect(bounds, Qt::IntersectClip);
    if (rtl) {
        painter.translate(bounds.left()+bounds.right()+1,0);
        painter.scale(-1,1);
    }
    painter.setRenderHint(QPainter::Antialiasing,false);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (art.isNull()) {
        // Always maintain palette text contrast when a resource
        // is missing. Fallback does not replace the real enabled/checked state.
        painter.fillRect(bounds,QApplication::palette().color(QPalette::Button));
    } else if (bounds.width()<=left+right || bounds.height()<=top+bottom) {
        painter.drawPixmap(bounds,art,art.rect());
    } else {
        // Four physical pixels per DIP. Adjacent spans share the same logical
        // edge; QPainter rounds the outer and inner edges only once at each DPI.
        const int ax[]{0,4*left,art.width()-4*right,art.width()};
        const int ay[]{0,4*top,art.height()-4*bottom,art.height()};
        const int x[]{bounds.left(),bounds.left()+left,bounds.right()+1-right,bounds.right()+1};
        const int y[]{bounds.top(),bounds.top()+top,bounds.bottom()+1-bottom,bounds.bottom()+1};
        for (int j=0;j<3;++j) for (int i=0;i<3;++i) {
            if (x[i+1]==x[i] || y[j+1]==y[j]) continue;
            painter.drawPixmap(QRect(x[i],y[j],x[i+1]-x[i],y[j+1]-y[j]),art,
                               QRect(ax[i],ay[j],ax[i+1]-ax[i],ay[j+1]-ay[j]));
        }
    }
    if (!enabled || hover) {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        auto muted=QApplication::palette().color(QPalette::Window);
        muted.setAlpha(96);
        painter.setBrush(enabled?QColor(235,244,255,16):muted);
        painter.drawRoundedRect(QRectF(bounds).adjusted(1.5,1.5,-1.5,-1.5),3.0,3.0);
    }
    painter.restore();
}
} // namespace detail

inline void combo(QPainter& painter, QRect bounds, bool open, bool down,
                  bool hovered=false, bool enabled=true, bool rtl=false) {
    const auto* file=enabled&&down?"combo-down.png":enabled&&open?"combo-open.png":"combo-up.png";
    detail::plate(painter,bounds,file,8,7,30,7,hovered&&!open&&!down,enabled,rtl);
}
inline void popup(QPainter& painter, QRect bounds) {
    detail::plate(painter,bounds,"popup.png",8,8,8,8,false,true);
}
inline void row(QPainter& painter, QRect bounds, bool current, bool hovered,
                bool down=false, bool enabled=true) {
    if (!current && (!enabled || !(hovered||down))) return;
    const auto* file=enabled&&down?"row-down.png":enabled&&hovered?"row-hover.png":"row-selected.png";
    detail::plate(painter,bounds,file,6,6,6,6,false,enabled);
}
inline void formatSwitch(QPainter& painter, QRect bounds, bool on, bool down,
                         bool hovered=false, bool enabled=true) {
    if (bounds.isEmpty()) return;
    down=enabled&&down;
    const auto* file=on?(down?"format-on-down.png":"format-on.png"):
                        (down?"format-off-down.png":"format-off.png");
    // A fixed physical module at the centre of a larger hit target. Do not
    // stretch, animate-scale, or shrink the lamp to convey a press.
    QSize size(36,26);
    if (size.width()>bounds.width() || size.height()>bounds.height())
        size.scale(bounds.size(),Qt::KeepAspectRatio);
    const auto origin=bounds.topLeft()+QPoint((bounds.width()-size.width())/2,
                                              (bounds.height()-size.height())/2);
    detail::plate(painter,QRect(origin,size),file,0,0,0,0,hovered&&!down,enabled);
}
} // namespace ui::hardware
