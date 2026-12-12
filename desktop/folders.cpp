// SPDX-License-Identifier: GPL-3.0-only
#include "folders.hpp"
#include <QDir>

namespace ui {
// Lexical normalization only. Never stat network/removable volumes while
// restoring settings or typing in the picker. The worker resolves aliases.
QString Folders::normalized(QString path) {
    if(path.isEmpty() || path.size()>1536 || path.startsWith(':'))return {};
    for(QChar c:path)if(c.category()==QChar::Other_Control)return {};
    path=QDir::fromNativeSeparators(path);
#ifdef Q_OS_WIN
    if(path.startsWith("//./") || path.startsWith("//?/") ||
       !(path.startsWith("//") || (path.size()>=3 && path[0].isLetter() && path.mid(1,2)==":/")))return {};
#endif
    if(!QDir::isAbsolutePath(path))return {};
    return QDir::cleanPath(path);
}
QString Folders::identity(QString path){
#ifdef Q_OS_WIN
    return path.toCaseFolded();
#else
    return path;
#endif
}
FolderResult Folders::add(Source source,QString path){
    auto clean=normalized(path);
    if(clean.isEmpty())return FolderResult::Invalid;
    auto& entries=roots[int(source)];
    const auto key=identity(clean);
    for(const auto& current:entries)if(identity(current)==key)return FolderResult::Duplicate;
    if(entries.size()>=limit)return FolderResult::Full;
    entries.append(clean);return FolderResult::Added;
}
bool Folders::remove(Source source,int i){
    auto& entries=roots[int(source)];
    if(i<0 || i>=entries.size())return false;
    entries.removeAt(i);
    return true;
}
} // namespace ui
