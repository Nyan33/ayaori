// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QStringList>

namespace ui::setup {
enum class Page { Welcome, Updates, Themes, Plugins, Done };
enum class Status { Fresh, Started, Later, Complete, Existing, Unreadable };

// This is per-profile, not part of a song. Only a *completed* setup can
// authorize a check at launch. Interrupted installations are never replayed.
struct State {
    Status status=Status::Fresh;
    Page page=Page::Welcome;
    bool updates=false;
    QString theme,root;
    QStringList selected;
    bool autoOpen() const { return status==Status::Fresh || status==Status::Started; }
    bool checkOnLaunch() const { return status==Status::Complete && updates; }
    static State read(const QString& preferences);
    bool write(const QString& preferences) const;
};

}
