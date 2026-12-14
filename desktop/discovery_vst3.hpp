// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "library.hpp"
#include <QFileInfo>
namespace ui {
// Passive inventory only. The optional moduleinfo is a hint, not proof.
QList<Entry> vst3Candidates(Entry,const QFileInfo&,bool hasWorker,qint64& metadataBudget);
}
