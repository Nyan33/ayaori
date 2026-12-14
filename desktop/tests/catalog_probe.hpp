// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QDir>
#include <QFile>

namespace ui::workflow {
// Metadata only: do not approve or instantiate this bundle. The filename,
// vendor and processor names differ to catch accidental metadata matches.
struct CatalogProbe {
    QString bundle,binary,info;
    QByteArray header;
    bool write(const QDir& root){
        auto put=[](const QString& file,const QByteArray& bytes){
            QFile f(file);
            return f.open(QIODevice::WriteOnly) && f.write(bytes)==bytes.size();
        };
#ifdef Q_OS_WIN
        #if defined(_M_ARM64) || defined(__aarch64__)
        const QString arch="arm64-win";
        #else
        const QString arch="x86_64-win";
        #endif
        const QString extension=".vst3";
        header=QByteArray("MZ");
#else
        #ifdef __aarch64__
        const QString arch="aarch64-linux";
        #else
        const QString arch="x86_64-linux";
        #endif
        const QString extension=".so";
        header=QByteArray::fromHex("7f454c4602");
#endif
        // Deliberately non-loadable: the inventory must never run the binary.
        bundle=root.filePath("Acme/Piano.vst3");
        const auto resources=bundle+"/Contents/Resources";
        const auto platform=bundle+"/Contents/"+arch;
        if(!root.mkpath(platform)||!root.mkpath(resources))return false;
        binary=platform+"/Piano"+extension;
        if(!put(binary,header+QByteArray(128,0)))return false;
        info=resources+"/moduleinfo.json";
        return put(info,R"({
          // SDK-style metadata with comments and trailing commas
          "Classes":[
            {"CID":"abcdef0123456789abcdef0123456789","Category":"Audio Module Class",
             "Name":"Écho","Vendor":"Acme // works","Sub Categories":["Instrument","Synth",],},
            {"CID":"0123456789abcdef0123456789abcdef","Category":"Audio Module Class",
             "Name":"Late","Sub Categories":["Fx","Delay",],},
            {"CID":"ffffffffffffffffffffffffffffffff","Category":"Component Controller Class",
             "Name":"Controller","Sub Categories":["Instrument"],}
          ],})");
    }
};
}
