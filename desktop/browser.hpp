// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "samples.hpp"
#include <QComboBox>
#include <QFileSystemModel>
#include <QLineEdit>
#include <QSortFilterProxyModel>
#include <QTreeView>

namespace ui {
struct Window;
class CatalogView;
struct ProjectBrowser;
struct Browser final : QWidget {
    Window& w;
    CatalogView* catalog;
    ProjectBrowser* project;
    QFileSystemModel* fs;
    QSortFilterProxyModel* filtered;
    QTreeView* view;
    QLineEdit* search;
    QComboBox* locations;
    QVBoxLayout* box;
    Button *favorite,*back,*up;
    QWidget *audition,*wave;
    QLabel *sampleName,*info;
    Button *listen,*autoListen,*assign;
    ayaori::SamplePtr sample;
    unsigned sequence=0,previewEpoch=0;
    bool previewing() const;
    QString selection;
    void choose(const QModelIndex& idx);
    void play();
    void attach(int track);
    void syncPreview();
    void hideEvent(QHideEvent*) override;
    QString current;
    QStringList recent,stars;
    explicit Browser(Window& owner,const QString& path);
    void applyDensity();
    void browse(QString path,bool remember=true);
    void setFavorite();
    void refreshLocations();
    void updateCount();
    QString fileAt(const QModelIndex& idx) const;
    void addSample();
    void activate(QModelIndex idx);
};
}
