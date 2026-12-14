// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "vst_binding.hpp"
#include <QString>

namespace ui {
// Session-local approval covers the exact processor and module, not a
// filename, a folder, a preset, or other processors in the same bundle.
inline QString approvalKey(const ayaori::VstBinding& binding) {
    return QString::fromStdString(binding.classId+":"+binding.binarySha);
}
}
