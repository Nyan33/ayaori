// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "library.hpp"
#include <QWidget>
#include <functional>
class QLineEdit;
class QComboBox;
class QListView;
class QPushButton;
class QLabel;
class QToolButton;

namespace ui {
struct Window;
enum class CatalogUse { Sidebar, Instrument, Effect };
class CatalogView final : public QWidget {
    class Filter;
    Window& w;
    CatalogUse use;
    int fixedBus;
    bool replace;
    QString relinkClass;
    QComboBox* filter;
    QLineEdit* search;
    QListView* results;
    Filter* proxy;
    QPushButton* action;
    QPushButton* recover=nullptr;
    QWidget* noResults;
    QLabel *empty,*guide;
    QPushButton* unidentified=nullptr;
    bool samples=false;
    void chooseUnclassified();
    QWidget* refresh;
    QToolButton* vstFilter=nullptr;
    QPushButton* replaceTrack=nullptr;
    bool composing=false,dragging=false;
    int bus() const;
    const Entry* selected() const;
    bool asEffect(const Entry&) const;
    void activate(bool explicitReplacement=false);
    void resetList();
    bool eventFilter(QObject*,QEvent*) override;
public:
    CatalogView(Window&,CatalogUse,int fixedBus=-1,bool replace=false,bool allowExternal=true);
    std::function<void(Entry,int)> choose;
    void focusSearch();
    void showVst3(QString expectedClass={});
    void showSamples(bool);
    void applyDensity();
    void previewDrop(bool active);
    void sync();
};
} // namespace ui
