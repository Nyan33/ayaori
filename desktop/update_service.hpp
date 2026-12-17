// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QObject>
#include <QStringList>
#include <functional>
#include <memory>

namespace ui::updates {
struct Product {
    QString id, name, description, version;
    bool available=false, studio=false;
    QString reason;
    QString installedVersion, releaseUrl;
    QString role;
    qint64 bytes=0;
};
struct Result {
    bool ok=false, cancelled=false;
    QString message;
    QList<Product> products;
    QStringList installed; // Successfully committed plug-in IDs, not authorizations.
    QString studioStaged;   // New, versioned directory. Never run or replace Studio here.
};
using Done = std::function<void(Result)>;
// Only compiled-in release inventory is executable provenance. A local
// installer receipt and a self-declared manifest are not.
bool verifiedPinnedPlugin(const QString& path,const QString& pluginId,const QString& version);
using Progress = std::function<void(QString,int)>; // Product ID and percentage, UI thread.

class Service final : public QObject {
public:
    explicit Service(QObject* owner=nullptr);
    ~Service() override;
    static QList<Product> catalog(); // Offline plug-ins, including unavailable entries.
    bool busy() const;
    void clearOffers(); // Entering setup again: use the exact offline versions shown.
    // Calls return true iff a single asynchronous completion is scheduled.
    // No callbacks after destruction. Don't dismiss the transaction view while
    // busy: cancel(), then wait for Done (including rollback) before leaving.
    bool check(bool optedIn, QString pluginRoot, Done done);
    // Call only from an explicit confirmation. Empty selection is a no-op.
    // The chosen root must already exist. Register that root for metadata-only
    // discovery after success; this service never updates the execution pins.
    bool install(QStringList ids, QString pluginRoot, Done done, Progress progress={});
    void cancel();
private:
    struct Private;
    std::unique_ptr<Private> d;
};
} // namespace ui::updates
