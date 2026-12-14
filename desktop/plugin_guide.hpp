// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QLabel>

namespace ui {
// A single static link. Scans, searches and showing an empty page never
// visit the network, fetch artwork, or open a plug-in-supplied URL.
inline QLabel* pluginGuide(){
    auto* label=new QLabel;
    label->setObjectName("pluginGuide");
    label->setTextFormat(Qt::RichText);
    label->setTextInteractionFlags(Qt::TextBrowserInteraction);
    label->setFocusPolicy(Qt::StrongFocus);
    label->setOpenExternalLinks(true);
    label->setText("<a href=\"https://github.com/Nyan33/ayaori#external-instruments\">Get plug-ins · GitHub</a>");
    label->setAccessibleName("Find compatible plug-ins and installation instructions on GitHub");
    label->setToolTip("Open the Ayaori installation guide in a browser");
    label->setMinimumHeight(30);
    return label;
}
}
