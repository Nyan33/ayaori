// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "../project_assets.hpp"
#include <QListWidget>
#include <QTabBar>

class QDropEvent;
namespace ui {
struct Window;
// Keep a visible recovery sheet in sync after edits; open only when a
// document is loaded or the user explicitly asks for it.
void syncMissingAssets(Window&,bool onLoad=false);
void recheckLocalVstFiles(Window&);
void locateRecording(Window&,const ayaori::SamplePtr&);
struct ProjectBrowser final : QWidget {
    enum Kind { Audio, Patterns, Automation };
    struct Item {
        Kind kind;
        int id;
        QString label,hint;
        int uses=0,samplers=0;
        ayaori::SamplePtr sample;
        std::vector<ayaori::assets::Position> tracks;
        bool operator==(const Item&) const=default;
        bool missing() const { return sample && sample->source.missing; }
        bool placeable() const { return !missing() && (kind!=Automation || !uses); }
        bool sameKey(const Item& b) const {
            return kind==b.kind && id==b.id && ayaori::assets::sameSource(sample,b.sample);
        }
    };
    Window& w;
    QTabBar* kinds;
    QListWidget* list;
    Button* more;
    QWidget* header;
    QLabel* empty;
    std::vector<Item> items;
    explicit ProjectBrowser(Window&);
    void applyDensity();
    void sync();
    void reset();
    void menu(QPoint screen);
    void activate(int row);
    bool place(Item,int track,int tick);
    void remove();
    void duplicate();
    void selectUnused();
    bool validDrag(const QDropEvent*) const;
    bool acceptsDrop(int track) const;
    bool drop(int track,int tick);
    bool dragging() const {return dragRow>=0;}
    void startDrag();
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    bool eventFilter(QObject*,QEvent*) override;
private:
    int dragRow=-1;
    unsigned revision=0;
    std::vector<Item> rows() const;
    void open(const Item&,ayaori::assets::Position);
    int target(const Item&) const;
};
}
