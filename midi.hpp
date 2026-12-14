// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "export.hpp"
#include <iosfwd>

namespace ayaori::midi {
void write(std::ostream&,const Song&,const ExportSpec&,ExportMonitor* monitor=nullptr);
}
