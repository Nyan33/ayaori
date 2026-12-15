// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QGuiApplication>
#include <QImage>
#include <QPalette>
#include <QPixmapCache>
#include <QVariant>
#include <utility>

namespace ayaori::devices {
// The light Studio finishes, never a desktop palette on the standalone rack.
inline bool studioLightFinish(const QPalette& palette) {
    return palette.window().color().lightness()>127
        && !qGuiApp->property("ayaoriHardwareFinish").toString().isEmpty();
}
// The standalone rack has no dependency on Studio's desktop themes. It keeps
// its original plates until the host supplies a finish id and matching assets.
// Called only by GUI paint paths. Cache immutable plates by finish, never by
// dial position: a full turn needs just one decoded image.
inline QPixmap finishArt(const QString& name,const QPixmap& original={}) {
    const auto finish=qGuiApp->property("ayaoriHardwareFinish").toString();
    if(finish.isEmpty())return original;
    const auto path=QStringLiteral(":/ayaori/finishes/")+finish+"/"+name;
    QPixmap plate;
    if(QPixmapCache::find(path,&plate))return plate;
    QImage image(path);
    if(image.isNull() || (!original.isNull() && image.size()!=original.size()))return original;
    plate=QPixmap::fromImage(std::move(image));
    QPixmapCache::insert(path,plate);
    return plate;
}
inline QPixmap switchArt(bool power,bool lit,bool down,const QPixmap& original) {
    const auto name=(power?QStringLiteral("power"):QStringLiteral("sync"))
        +(lit?"-on":"-off")+(down?"-down.png":".png");
    return finishArt(name,original);
}
} // namespace ayaori::devices
