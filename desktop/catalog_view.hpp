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

namespace ui {
struct Window;
enum class CatalogUse { Sidebar, Instrument, Effect };
class CatalogView final : public QWidget {
    class Filter;
    Window& w;
    CatalogUse use;
    int fixedBus;
    bool replace;
    QComboBox* filter;
    QLineEdit* search;
    QListView* results;
    Filter* proxy;
    QPushButton* action;
    QLabel* empty;
    QWidget* refresh;
    int bus() const;
    const Entry* selected() const;
    void activate();
    void resetList();
    bool eventFilter(QObject*,QEvent*) override;
public:
    CatalogView(Window&,CatalogUse,int fixedBus=-1,bool replace=false);
    std::function<void(Entry,int)> choose;
    void focusSearch();
    void applyDensity();
    void sync();
};
} // namespace ui
