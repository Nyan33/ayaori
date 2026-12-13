// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QToolButton>
#include <functional>

namespace ui {
inline const QColor deck("#24282e"), slab("#30343b"), bed("#1f2227"), floorInk("#191c20");
inline const QColor seam("#111419"), grid("#41454d"), ink("#eef0f3"), dim("#aab1bb"), low("#929aa6");
inline const QColor amber("#ffb85a"), blue("#83b9de"), sea("#78cbb6"), violet("#c1a6f1"), red("#f98680");
inline const QColor trackColor[] = {blue, sea, violet, amber};
inline const QString trackName[] = {"Drums","Bass","Lead","Master"};
enum class G { Undo,Redo,Home,Stop,Play,Pause,Loop,Browser,Arrange,Piano,Automation,Mixer,
    Folder,Up,Back,Forward,Search,Clear,Phones,Sound,Add,Minus,Copy,Select,Draw,Erase,Grid,Ghost,
    Maximize,Collapse,More,Settings,Flag,Export,Save,Star,Glide,Spectrum,Keyboard,Count };
QFont type(int pixels, bool bold=false, bool mono=false);
void style();
void glyph(QPainter&,G,QRectF,QColor);
void text(QPainter&,QRectF,const QString&,QColor,int=12,bool=false,
          Qt::Alignment=Qt::AlignVCenter|Qt::AlignLeft,bool mono=false);
void line(QPainter&,int x,int y,int x2,int y2,QColor);
struct Button : QToolButton {
    G symbol;
    bool hardware;
    int desktopWidth=34;
    Button(G,const QString& title,bool hardware=false);
    void paintEvent(QPaintEvent*) override;
};
Button* button(QBoxLayout*,G,const QString&,std::function<void()>,int width=34,bool hardware=false);
QHBoxLayout* row(QWidget*, int margin=0,int space=0);
QVBoxLayout* column(QWidget*,int margin=0,int space=0);
QWidget* bar(QBoxLayout*,int height=40);
void gap(QBoxLayout*,int pad=8);
QLabel* label(QBoxLayout*,QString,QColor color=ink,int size=12,bool bold=false,bool mono=false);
QString noteName(int pitch);
QString clipName(int track,int slot);
}
