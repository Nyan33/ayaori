// SPDX-License-Identifier: GPL-3.0-only
#include "update_internal.hpp"
#include "folders.hpp"
#include "../third_party/ayplug/catalog.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSet>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <algorithm>
#include <vector>
#if defined(Q_OS_WIN)
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace ui::updates::detail {
bool linked(const QString& path) {
    const QFileInfo f(path);
    if (f.isSymLink() || f.isJunction()) return true;
#ifdef Q_OS_WIN
    const auto native=QDir::toNativeSeparators(path).toStdWString();
    auto attr=GetFileAttributesW(native.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return false;
#endif
}
namespace {
constexpr auto unsafeFolder="Choose a local, writable folder, not a drive root, link or plug-in bundle.";
constexpr auto modified="This plug-in is not managed by Studio or its files have changed. Update it manually.";
constexpr auto receiptFile=".ayaori-install.json";

QString safeRoot(const QString& path) {
    const auto root=Folders::normalized(path);
    require(!root.isEmpty() && !root.startsWith("//") && !QDir(root).isRoot(),unsafeFolder);
    auto current=root;
    for (;;) {
        require(!current.endsWith(".ayplug",Qt::CaseInsensitive) &&
                !current.endsWith(".ayplug.data",Qt::CaseInsensitive) &&
                !current.endsWith(".vst3",Qt::CaseInsensitive) && !linked(current) &&
                QFileInfo(current).isDir(),unsafeFolder);
        if (QDir(current).isRoot()) break;
        auto parent=QFileInfo(current).absolutePath();
        require(!parent.isEmpty() && parent!=current,unsafeFolder);
        current=parent;
    }
    require(Folders::identity(QFileInfo(root).canonicalFilePath())==Folders::identity(root),unsafeFolder);
    return root;
}
bool exclusiveRename(const QString& from,const QString& to) {
    // No copy/delete fallback. Refuse existing files, including empty directories.
#if defined(Q_OS_WIN)
    return MoveFileExW(QDir::toNativeSeparators(from).toStdWString().c_str(),
                       QDir::toNativeSeparators(to).toStdWString().c_str(),MOVEFILE_WRITE_THROUGH);
#elif defined(Q_OS_LINUX) && defined(SYS_renameat2)
    return ::syscall(SYS_renameat2,AT_FDCWD,QFile::encodeName(from).constData(),
                     AT_FDCWD,QFile::encodeName(to).constData(),RENAME_NOREPLACE)==0;
#else
    Q_UNUSED(from)
    Q_UNUSED(to)
    return false;
#endif
}
bool exchange(const QString& first,const QString& second) {
#if defined(Q_OS_LINUX) && defined(SYS_renameat2)
    return ::syscall(SYS_renameat2,AT_FDCWD,QFile::encodeName(first).constData(),
                     AT_FDCWD,QFile::encodeName(second).constData(),RENAME_EXCHANGE)==0;
#else
    Q_UNUSED(first)
    Q_UNUSED(second)
    return false;
#endif
}
QByteArray smallFile(const QString& path) {
    QFile f(path);
    if (linked(path) || !QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly) ||
        f.size()<=0 || f.size()>4096) return {};
    return f.read(4096);
}
QString installedVersion(const Spec& s,const QString& target,const QString& dir) {
    if (linked(dir) || !QFileInfo(dir).isDir()) return {};
    const auto bytes=smallFile(dir+"/manifest.json");
    const auto report=ayaori::sdk::parse({bytes.constData(),size_t(bytes.size())},target.toStdString());
    const auto& m=report.meta;
    if (report.status!=ayaori::sdk::Status::ok || m.id!=s.pluginId.toStdString() ||
        m.vendor!="Ayaori" || m.abi!=2) return {};
    const auto version=QString::fromStdString(m.version);
    return validVersion(version)?version:QString();
}
// A receipt is only a local change detector, never proof of origin or a
// permission to execute. The signature of a downloaded package is independent.
QByteArray inventory(const QString& dir, const Stop& stop) {
    QJsonObject files;
    QStringList pending={QString()};
    qint64 total=0;
    require(!linked(dir) && QFileInfo(dir).isDir(),modified);
    while (!pending.isEmpty()) {
        auto relative=pending.takeLast();
        const auto root=dir+"/"+relative;
        require(QFileInfo(root).isReadable() && !linked(root),modified);
        QDirIterator entries(root,QDir::NoDotAndDotDot|QDir::AllEntries|QDir::Hidden|QDir::System);
        while (entries.hasNext()) {
            checkpoint(stop);
            const auto file=entries.nextFileInfo();
            const auto key=relative+file.fileName();
            require(!linked(file.filePath()) && key.count('/')<=16 && files.size()<4097,modified);
            if (key==receiptFile) continue;
            if (file.isDir()) {
                pending.append(key+"/");
                files.insert(key+"/",true);
                continue;
            }
            require(file.isFile() && file.size()>=0 && file.size()<=48*MiB,modified);
            QFile input(file.filePath());
            require(input.open(QIODevice::ReadOnly),modified);
            QCryptographicHash hash(QCryptographicHash::Sha256);
            while (!input.atEnd()) {
                checkpoint(stop);
                const auto block=input.read(65536);
                total+=block.size();
                require(!block.isEmpty() && total<=128*MiB,modified);
                hash.addData(block);
            }
            require(input.error()==QFileDevice::NoError && input.pos()==file.size(),modified);
            files.insert(key,QString::fromLatin1(hash.result().toHex()));
        }
    }
    return QCryptographicHash::hash(QJsonDocument(files).toJson(QJsonDocument::Compact),
                                    QCryptographicHash::Sha256).toHex();
}
void receipt(const Asset& a,const QString& dir,const Stop& stop) {
    const QJsonObject record{{"schema",1},{"id",a.spec.id},{"version",a.product.version},
                             {"archive",QString::fromLatin1(a.digest)},
                             {"inventory",QString::fromLatin1(inventory(dir,stop))}};
    const auto bytes=QJsonDocument(record).toJson(QJsonDocument::Compact);
    QFile file(dir+"/"+receiptFile);
    require(file.open(QIODevice::NewOnly|QIODevice::WriteOnly) && file.write(bytes)==bytes.size() &&
            file.flush(),"Cannot save the installation receipt.");
}
bool managed(const QString& dir,const Asset& asset,const QString& version,const Stop& stop) {
    const auto& s=asset.spec;
    const auto path=dir+"/"+receiptFile;
    if (!QFileInfo::exists(path) && !linked(path)) {
        // Existing users may have installed the official package by hand.
        // Match every file against the compiled release, not just manifest.json.
        const auto shipped=knownReleaseInventory(s.id,asset.target,version);
        return !shipped.isEmpty() && inventory(dir,stop)==shipped;
    }
    auto rec=QJsonDocument::fromJson(smallFile(path)).object();
    if (rec["schema"].toInt()!=1 || rec["id"].toString()!=s.id || rec["version"].toString()!=version ||
        rec["archive"].toString().size()!=64) return false;
    return rec["inventory"].toString().toLatin1()==inventory(dir,stop);
}
void validateDestination(const Asset& a,const QString& path,const Stop& stop) {
    const auto& previous=a.product.installedVersion;
    require(!linked(path),unsafeFolder);
    if (previous.isEmpty() || a.spec.studio()) {
        require(!QFileInfo::exists(path),a.product.name+" already exists. Existing files were not replaced.");
        return;
    }
    require(validVersion(previous) &&
            QVersionNumber::fromString(previous)<QVersionNumber::fromString(a.product.version) &&
            installedVersion(a.spec,a.target,path)==previous && managed(path,a,previous,stop),
            modified);
}
} // namespace

Check checkReleases(const QString& root,const QString& target,const QString& studioVersion,
                    const Stop& stop,const Transport& get) {
    Check c;
    auto& result=c.result;
    QStringList failures;
    try {
        QString directory;
        if (!root.isEmpty()) {
            try { directory=safeRoot(root); }
            catch (const Problem& e) { failures.append(e.message); }
        }
        for (const auto& spec : allowlist()) {
            checkpoint(stop);
            if (!spec.studio() && directory.isEmpty()) continue;
            const auto path=directory+"/"+spec.bundle();
            const auto installed=spec.studio()?studioVersion:installedVersion(spec,target,path);
            if (installed.isEmpty()) continue; // Fresh install uses the offline catalog.
            try {
                const QUrl endpoint("https://api.github.com/repos/"+spec.repo()+"/releases/latest");
                const auto json=get(endpoint,metadataLimit,stop,{});
                checkpoint(stop);
                auto asset=readRelease(spec,target,installed,json);
                if (!asset) continue;
                if (!spec.studio() && asset->product.available &&
                    !managed(path,*asset,installed,stop)) {
                    asset->product.available=false;
                    asset->product.reason=modified;
                }
                result.products.append(asset->product);
                c.updates.insert(spec.id,*asset);
            } catch (const Problem& e) {
                checkpoint(stop);
                failures.append(spec.name+": "+e.message);
            }
        }
        result.ok=failures.empty();
        if (!failures.isEmpty()) result.message=failures.join("\n");
        else if (result.products.isEmpty()) result.message="No newer stable releases found.";
    } catch (const Problem& e) {
        c={};
        c.result.message=e.message;
        c.result.cancelled=stop.load();
    }
    return c;
}
namespace {
struct Stage {
    Asset asset;
    QString root, destination;
    std::unique_ptr<QTemporaryDir> work;
    bool exchanged=false, backedUp=false, published=false;
    QString incoming() const { return work->filePath("incoming"); }
    QString previous() const { return work->filePath("previous"); }
    void publish(const Stop& stop) {
        checkpoint(stop);
        require(safeRoot(root)==root && !linked(work->path()) && !linked(incoming()),unsafeFolder);
        // An early selection might have waited for several later downloads.
        // Re-check the staged processor, editor and media just before publication.
        verifyBundle(asset,incoming());
        validateDestination(asset,destination,stop);
        checkpoint(stop);
        if (!asset.spec.studio() && !asset.product.installedVersion.isEmpty()) {
            // Linux can atomically exchange complete non-empty directories.
            if (exchange(incoming(),destination)) {exchanged=true;return;}
            // Windows cannot replace a non-empty directory. Keep the old
            // bundle at a private recovery path until the entire batch commits.
            require(exclusiveRename(destination,previous()),
                    "Close the plug-in, then retry. Its previous version is unchanged.");
            backedUp=true;
        }
        require(exclusiveRename(incoming(),destination),
                "Could not move a package into place. Check the folder and retry.");
        published=true;
    }
    bool undo() const {
        if (exchanged) return exchange(incoming(),destination);
        if (published && !exclusiveRename(destination,incoming())) return false;
        return !backedUp || exclusiveRename(previous(),destination);
    }
};
}
Result apply(const QList<Asset>& selection,const QString& root,const QString& studioParent,
             const Stop& stop,const Transport& get,const Progress& progress) {
    Result out;
    if (selection.empty()) {out.ok=true;return out;}
    std::vector<std::unique_ptr<QLockFile>> locks;
    std::vector<Stage> stages;
    try {
        QSet<QString> ids,roots;
        stages.reserve(size_t(selection.size()));
        for (const auto& a : selection) {
            checkpoint(stop);
            const auto& p=a.product;
            require(p.available && p.id==a.spec.id && !ids.contains(p.id) &&
                    p.studio==a.spec.studio() && p.bytes>0 && a.digest.size()==64 &&
                    validVersion(p.version) && (a.target=="windows-x86_64" || a.target=="linux-x86_64"),
                    "Unsupported or repeated release selection.");
            if (p.studio) {
                require(validVersion(p.installedVersion) &&
                        QVersionNumber::fromString(p.version)>QVersionNumber::fromString(p.installedVersion),
                        "Studio can only stage a newer stable release.");
            }
            ids.insert(p.id);
            Stage stage;
            stage.asset=a;
            stage.root=safeRoot(p.studio?studioParent:root);
            stage.destination=stage.root+"/"+(p.studio?"AyaoriStudio-"+p.version:a.spec.bundle());
            validateDestination(a,stage.destination,stop);
            if (!roots.contains(Folders::identity(stage.root))) {
                auto path=stage.root+"/.ayaori-install.lock";
                auto lock=std::make_unique<QLockFile>(path);
                lock->setStaleLockTime(0);
                require(!linked(path) && !QFileInfo::exists(path) && lock->tryLock(0),
                        "The destination is read-only or another installation is in progress.");
                roots.insert(Folders::identity(stage.root));
                locks.emplace_back(std::move(lock));
            }
            // Staging stays on the destination volume and is ignored by both
            // the browser and the metadata-only scanner, even on a rescan.
            stage.work=std::make_unique<QTemporaryDir>(stage.root+"/.ayaori-XXXXXX.ayplug.data");
            require(stage.work->isValid() && QDir().mkdir(stage.incoming()),
                    "Could not create a private installation folder.");
            stages.emplace_back(std::move(stage));
        }
        for (auto& stage : stages) {
            checkpoint(stop);
            const auto& a=stage.asset;
            const auto& p=a.product;
            int sent=-1;
            const auto report=[&](int n) {
                if (progress && sent!=n) progress(p.id,n);
                sent=n;
            };
            report(0);
            const auto bytes=get(a.url(),p.bytes,stop,[&](qint64 size){
                report(int(80*std::clamp<qint64>(size,0,p.bytes)/p.bytes));
            });
            checkpoint(stop);
            report(82);
            extract(a,bytes,stage.incoming(),stop);
            if (!a.spec.studio()) receipt(a,stage.incoming(),stop);
            report(95);
        }
        // No package is visible until *all* downloads and checks have passed.
        for (auto& stage : stages) {
            stage.publish(stop);
            if (progress) progress(stage.asset.spec.id,98);
            checkpoint(stop);
        }
        for (const auto& stage : stages) {
            const auto& spec=stage.asset.spec;
            if (spec.studio()) out.studioStaged=stage.destination;
            else out.installed.append(spec.id);
        }
        out.ok=true;
        if (!out.installed.isEmpty())
            out.message="Installed. Review each plug-in before loading it in Studio.";
        if (!out.studioStaged.isEmpty()) {
            if (!out.message.isEmpty()) out.message+=" ";
            out.message+="New Studio staged separately. Save your work and exit before opening the new copy.";
        }
        if (progress) for (const auto& stage : stages) progress(stage.asset.spec.id,100);
        return out;
    } catch (const Problem& e) {
        out.message=e.message;
        out.cancelled=stop.load();
    } catch (...) {
        out.message="The installation could not finish. Check free space and retry.";
    }
    out.ok=false;
    out.installed.clear();
    out.studioStaged.clear();
    for (auto it=stages.rbegin(); it!=stages.rend(); ++it) {
        if (!it->undo()) {
            // Never discard a recovery copy if a filesystem lock prevents
            // rollback. The caller must not continue as if this succeeded.
            it->work->setAutoRemove(false);
            out.cancelled=false;
            out.message+=" Recovery needed: "+QDir::toNativeSeparators(it->work->path());
        }
    }
    return out;
}
} // namespace ui::updates::detail

namespace ui::updates {
bool verifiedPinnedPlugin(const QString& path,const QString& id,const QString& version){
    using namespace detail;
    try {
        const auto target=platform();
        for(const auto& spec:allowlist()){
            if(spec.studio() || spec.pluginId!=id)continue;
            const auto expected=knownReleaseInventory(spec.id,target,version);
            if(expected.isEmpty() || QFileInfo(path).fileName()!=spec.bundle() ||
               safeRoot(QFileInfo(path).absolutePath())!=QFileInfo(path).absolutePath() ||
               installedVersion(spec,target,path)!=version)return false;
            const Stop stop{false};
            return inventory(path,stop)==expected;
        }
    } catch(const Problem&) {}
    return false;
}
} // namespace ui::updates
