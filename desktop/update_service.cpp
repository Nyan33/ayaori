// SPDX-License-Identifier: GPL-3.0-only
#include "update_internal.hpp"
#include "folders.hpp"
#include <QCoreApplication>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QPointer>
#include <QTimer>
#include <QtConcurrentRun>
#include <mutex>

namespace ui::updates {
namespace {
struct Job {
    detail::Stop stop{false};
    std::mutex guard;
    QList<std::pair<QString,int>> queue;
    Progress progress;
    void post(const QString& id,int n) {
        if (!progress) return;
        std::lock_guard lock(guard);
        queue.emplaceBack(id,n);
    }
    void drain(QPointer<Service> owner) {
        QList<std::pair<QString,int>> events;
        {
            std::lock_guard lock(guard);
            queue.swap(events);
        }
        for (const auto& [id,n] : events) {
            if (!owner || stop.load()) return;
            progress(id,n);
        }
    }
};
using Run=std::function<detail::Check(Job&)>;
}
struct Service::Private {
    std::shared_ptr<Job> job;
    detail::Assets offers;
    QString checkedRoot;

    bool start(Service* owner,Done done,Progress progress,Run run,bool checking,QString root) {
        if (job || !done) return false;
        job=std::make_shared<Job>();
        job->progress=std::move(progress);
        auto* watcher=new QFutureWatcher<detail::Check>(owner);
        auto* timer=new QTimer(watcher);
        if (job->progress) {
            QObject::connect(timer,&QTimer::timeout,owner,[owner,active=job] {
                active->drain(owner);
            });
            timer->start(40);
        }
        QObject::connect(watcher,&QFutureWatcher<detail::Check>::finished,owner,
                         [this,owner,watcher,timer,checking,root,done=std::move(done),active=job] {
            timer->stop();
            auto completed=watcher->result();
            watcher->deleteLater();
            QPointer<Service> guard=owner;
            active->drain(guard);
            if (!guard) return;
            if (checking) {
                offers=std::move(completed.updates);
                checkedRoot=root;
            } else if (completed.result.ok) {
                for (const auto& id : completed.result.installed) offers.remove(id);
                if (!completed.result.studioStaged.isEmpty()) offers.remove("studio");
            }
            job.reset();
            done(std::move(completed.result));
        });
        // Only the GUI thread invokes user callbacks. The worker does not
        // touch Studio preferences or audio; it owns cancellation and rollback.
        watcher->setFuture(QtConcurrent::run([active=job,run=std::move(run)] {
            detail::Check c;
            try {
                detail::checkpoint(active->stop);
                return run(*active);
            } catch (const detail::Problem& e) {
                c.result.cancelled=active->stop.load();
                c.result.message=e.message;
            } catch (...) {
                c.result.message="Could not finish this request. Please try again.";
            }
            return c;
        }));
        return true;
    }
};
Service::Service(QObject* owner):QObject(owner),d(std::make_unique<Private>()) {}
Service::~Service() { cancel(); }
bool Service::busy() const { return bool(d->job); }
void Service::cancel() { if (d->job) d->job->stop.store(true); }
void Service::clearOffers() {
    if (!busy()) {d->offers.clear();d->checkedRoot.clear();}
}
QList<Product> Service::catalog() {
    auto entries=detail::bundled(detail::platform());
    QList<Product> products;
    for (const auto& spec : detail::allowlist()) {
        if (!spec.studio()) products.append(entries.value(spec.id).product);
    }
    return products;
}
bool Service::check(bool optedIn,QString root,Done done) {
    return d->start(this,std::move(done),{},[optedIn,root](Job& job) {
        if (!optedIn) {
            detail::Check noOp;
            noOp.result.ok=true;
            return noOp;
        }
        return detail::checkReleases(root,detail::platform(),AYAORI_VERSION,job.stop,detail::fetch);
    },true,root);
}
bool Service::install(QStringList ids,QString root,Done done,Progress progress) {
    if (busy() || !done) return false;
    const auto offers=d->offers;
    const auto checkedRoot=d->checkedRoot;
    const auto parent=QFileInfo(QCoreApplication::applicationDirPath()).absolutePath();
    return d->start(this,std::move(done),std::move(progress),
        [ids=std::move(ids),root,offers,checkedRoot,parent](Job& job) {
            // Pin the exact displayed release. Never resolve "latest" after
            // the user clicks Install, even if a newer tag just appeared.
            const auto entries=offers.isEmpty()?detail::bundled(detail::platform()):offers;
            QList<detail::Asset> selection;
            for (const auto& id : ids) {
                const auto asset=entries.constFind(id);
                detail::require(asset!=entries.cend() && asset->product.available,
                                "The selected package is not available for this build.");
                if (!offers.empty() && !asset->spec.studio()) {
                    detail::require(Folders::identity(Folders::normalized(root))==
                                    Folders::identity(Folders::normalized(checkedRoot)),
                                    "The installation folder changed. Check for updates again.");
                }
                selection.append(*asset);
            }
            detail::Check c;
            c.result=detail::apply(selection,root,parent,job.stop,detail::fetch,
                                   [&job](const QString& id,int n){job.post(id,n);});
            return c;
        },false,root);
}
} // namespace ui::updates
