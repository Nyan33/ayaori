// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../samples.hpp"
#include <QString>
#include <QList>
#include <atomic>
#include <functional>
class QWidget;

namespace ui::native::kinu {
struct Entry {QString path,category,name;std::string bank;};
using Index=QList<Entry>;
using Stop=std::shared_ptr<std::atomic_bool>;
using Render=std::function<ayaori::SamplePtr(const QString&,const Stop&)>;
// Only metadata for the approved package's canonical Presets child. No banks or DSP.
Index index(const QString& folder);
QString patchName(const Index&,const std::string& bank);
QString browse(QWidget* parent,const Index&,const std::string& currentBank,Render,
               std::function<bool(ayaori::SamplePtr)> play,std::function<void()> stop);
}
