// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../third_party/ayplug/media.hpp"
#include <QString>

namespace ui::native {
inline constexpr int IvoryProgram=9409;
inline constexpr std::string_view IvoryId="org.ayaori.ivory-cart";
inline constexpr std::string_view NoRefId="org.ayaori.noref";
inline constexpr std::string_view KinuId="org.ayaori.kinu";
QString bankTitle(std::string_view id);
QString bankFilter(std::string_view id);
// Only the approved package's own, canonical Presets child. Never an
// editor-supplied path, and never an invitation to scan arbitrary files.
QString factoryFolder(const QString& package);
struct MediaProgram {uint32_t bank,program;QString name;};
struct MediaBank {
    ayaori::sdk::BankPtr bytes;
    QString label;
    std::vector<MediaProgram> programs;
    bool has(uint32_t bank,uint32_t program) const noexcept;
};
using Media=std::shared_ptr<const MediaBank>;
// A project sidecar is named from the real saved project, never from a
// string inside it. Missing sidecars are observed, not created on open.
std::filesystem::path mediaDirectory(const QString& project,bool create);
ayaori::sdk::BankPtr readMediaFile(const QString&,bool soundFont);
Media describeMedia(ayaori::sdk::BankPtr,bool soundFont);
Media recallMedia(const QString& project,const std::string& pin,bool soundFont);
}
