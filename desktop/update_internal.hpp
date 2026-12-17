// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "update_service.hpp"
#include <QMap>
#include <QUrl>
#include <atomic>
#include <optional>

namespace ui::updates::detail {
constexpr qint64 MiB = 1024 * 1024;
constexpr qint64 metadataLimit = 512 * 1024;
struct Problem { QString message; };
inline void require(bool valid, const QString& why) {
    if (!valid) throw Problem{why};
}
using Stop = std::atomic_bool;
inline void checkpoint(const Stop& stop) {
    if (stop.load()) throw Problem{"Cancelled."};
}
struct Spec {
    QString id, name, description, stem, pluginId;
    bool qualified=false; // includes .ayplug before .zip
    QString role; // Short first-run category, independent of platform and release state.
    bool studio() const { return id == "studio"; }
    QString repo() const { return "Nyan33/ayaori" + (studio() ? QString() : "-" + id); }
    QString bundle() const { return stem + ".ayplug"; }
    QString page() const { return "https://github.com/" + repo() + "/releases"; }
    QString filename(const QString& target, const QString& version) const;
};
struct Asset {
    Spec spec;
    Product product;
    QString target;
    QByteArray digest; // lowercase hex, from the pinned catalog or authenticated API
    QByteArray shippedInventory; // tree of a matching manually unpacked public release
    QUrl url() const;
};
using Assets = QMap<QString,Asset>;
const QList<Spec>& allowlist();
QString platform();
Assets bundled(const QString& target);
QByteArray knownReleaseInventory(const QString& id,const QString& target,const QString& version);
bool validVersion(const QString& version);
std::optional<Asset> readRelease(const Spec&, const QString& target,
                                 const QString& installed, const QByteArray& response);
using Received = std::function<void(qint64)>;
using Transport = std::function<QByteArray(const QUrl&, qint64, const Stop&, const Received&)>;
// The production executable links the HTTPS implementation. The independent
// tests link a deterministic in-memory transport, not a runtime switch.
QByteArray fetch(const QUrl&, qint64 limit, const Stop&, const Received&);
bool allowedRedirect(const QUrl&);
struct Check {
    Result result;
    Assets updates;
};
Check checkReleases(const QString& root, const QString& target, const QString& studioVersion,
                    const Stop&, const Transport&);
Result apply(const QList<Asset>& selection, const QString& root, const QString& studioParent,
             const Stop&, const Transport&, const Progress&);
void extract(const Asset&, const QByteArray& zip, const QString& output, const Stop&);
void verifyBundle(const Asset&, const QString& dir);
bool linked(const QString& path);
} // namespace ui::updates::detail
