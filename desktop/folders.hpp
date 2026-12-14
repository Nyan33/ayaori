// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QStringList>
#include <array>

namespace ui {
enum class Source { Plugins, Samples };
enum class FolderResult { Added, Duplicate, Invalid, Full };
class Folders {
    std::array<QStringList,2> roots;
public:
    static constexpr int limit=24;
    // Custom folders remain user-removable; platform locations are an
    // independent preference so a rescan can pick up a new installation.
    bool systemVst3=true;
    static QStringList vst3Locations();
    static QString normalized(QString path);
    static QString identity(QString path);
    const QStringList& paths(Source source) const {return roots[int(source)];}
    FolderResult add(Source,QString path);
    bool remove(Source,int index);
    bool operator==(const Folders&) const = default;
};
} // namespace ui
