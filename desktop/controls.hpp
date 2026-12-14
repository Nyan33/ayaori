// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QToolButton>
#include <QTimer>
#include <functional>
#include "src/devices/state.hpp"

namespace ui {
inline QColor deck("#24282e"), slab("#30343b"), bed("#1f2227"), floorInk("#191c20");
inline QColor seam("#111419"), grid("#41454d");
inline const QColor ink("#eef0f3"), dim("#aab1bb"), low("#929aa6");
inline QColor amber("#ffb85a");
inline const QColor blue("#83b9de"), sea("#78cbb6"), violet("#c1a6f1"), red("#f98680");
inline auto trackColor=[]{
    std::array<QColor,ayaori::devices::Master+1> palette{};
    const QColor colors[]={blue,sea,violet,QColor("#efa37e"),QColor("#d4d980"),QColor("#dc8eab"),
        QColor("#81d6da"),QColor("#94a7ec"),QColor("#b2cc91"),QColor("#dc9de0"),QColor("#e4c998"),
        QColor("#a4b9d1"),QColor("#e99292"),QColor("#9adbaa"),QColor("#bcafe2"),QColor("#e8a996")};
    for(int t=0;t<ayaori::devices::Master;++t)palette[t]=colors[t%std::size(colors)];
    palette.back()=amber;return palette;
}();
enum class G { Undo,Redo,Home,Stop,Play,Pause,Loop,Browser,Arrange,Piano,Automation,Mixer,
    Folder,Up,Back,Forward,Search,Clear,Phones,Sound,Add,Minus,Copy,Select,Draw,Erase,Grid,Ghost,
    Maximize,Collapse,More,Settings,Flag,Export,Save,Star,Glide,Spectrum,Keyboard,Magnet,
    PitchSnap,Return,Rescan,Metronome,Follow,Capture,Count };
QFont type(int pixels, bool bold=false, bool mono=false);
void style();
enum class Theme;
enum class Accent;
QColor themeAccent(Theme,Accent);
void applyTheme(Theme,Accent);
// Three rendered key positions, independent of the shared panel recess.
// Width changes only the centre strip; the rolled edges retain their shape.
void drawKeycap(QPainter&,QRect,bool down,bool latched,bool hovered=false,bool focused=false);
void drawKeyWell(QPainter&,QRect);
// Bank owns the fixed lip. The buttons own only their moving surfaces.
struct KeyBank final : QWidget {
    QHBoxLayout* keys;
    explicit KeyBank(const QString& name);
    void paintEvent(QPaintEvent*) override;
};
void glyph(QPainter&,G,QRectF,QColor,bool latched=false);
void text(QPainter&,QRectF,const QString&,QColor,int=12,bool=false,
          Qt::Alignment=Qt::AlignVCenter|Qt::AlignLeft,bool mono=false);
void line(QPainter&,int x,int y,int x2,int y2,QColor);
// Short notifications do not reserve a row of the editor. They are plain
// text (paths may contain markup) and never intercept editing gestures.
class Notice final : public QLabel {
    QTimer expiry;
public:
    explicit Notice(QWidget* owner);
    void setText(const QString&);
    void place();
};
// Track how focus reached this widget. Window-level keyboard navigation
// stays set when a mouse click lands on the *already focused* control.
struct KeyFocus {
    bool active=false;
    void observe(const QEvent*);
    bool visible(const QWidget* owner) const {return active && owner->hasFocus();}
};
struct Button : QToolButton {
    KeyFocus keyboard;
    G symbol;
    bool hardware,banked=false;
    int desktopWidth=34;
    Button(G,const QString& title,bool hardware=false);
    bool event(QEvent*) override;
    void paintEvent(QPaintEvent*) override;
};
Button* button(QBoxLayout*,G,const QString&,std::function<void()>,int width=34,bool hardware=false);
QHBoxLayout* row(QWidget*, int margin=0,int space=0);
QVBoxLayout* column(QWidget*,int margin=0,int space=0);
QWidget* bar(QBoxLayout*,int height=40);
void gap(QBoxLayout*,int pad=8);
QLabel* label(QBoxLayout*,QString,QColor color=ink,int size=12,bool bold=false,bool mono=false);
QString noteName(int pitch);
}
