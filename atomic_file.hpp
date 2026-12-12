// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <filesystem>
#include <functional>
#include <iosfwd>

namespace ayaori::io {
// The writer must throw on cancellation. Final publication happens only
// after successful callback, flush, and close of a sibling staging file.
void writeAtomic(const std::filesystem::path&,const std::function<void(std::ostream&)>& writer);
}
