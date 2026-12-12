// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "sound.hpp"
#include "preferences.hpp"
#include "project.hpp"
#include <QComboBox>
#include <QMenuBar>
#include <QSplitter>
#include <QTimer>
#include <QSpinBox>
#include <optional>

namespace ui {
using namespace ayaori;
enum class View {Arrange,Piano,Automation,Mixer};
struct Window;
struct Browser;

struct Pane:QWidget {
    Window& w;
    explicit Pane(Window& window):w(window){}
    virtual void sync(){update();}
};
struct Arrangement:Pane {
    using Pane::Pane;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    int left() const;
    QRect cell(int track,int slot) const;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
};
struct Roll:Pane {
    using Pane::Pane;
    static constexpr int rows=25;
    int bases[3]={25,29,49};
    int selected=-1,velocity=96,length=4,step=1;
    bool seeking=false;
    bool ghost=true,erase=false;
    QRect gridRect() const;
    QRect noteRect(const Note&) const;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void removeSelected();
};
struct Lanes:Pane {
    using Pane::Pane;
    void paintEvent(QPaintEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
};
struct Mixer:Pane {
    explicit Mixer(Window&);
    void sync() override;
    class QSliderType;
    std::array<QSliderType*,3> faders;
};
struct Window final:QWidget {
    explicit Window(bool test=false,QString settingsFile={},QString folder={});
    bool testing;
    Preferences prefs;
    QString settingsPath;
    History history;
    Song saved;
    Song& song=history.song;
    ClockMap clock;
    Sound sound;
    QString file;
    int track=2,slot=0;
    View mode=View::Arrange;
    Arrangement* arrange;
    Roll* roll;
    Lanes* lanes;
    Mixer* mixer;
    QWidget *rollBox,*workspace;
    QSplitter *split,*body;
    QMenuBar* menus;
    QMenu *fileMenu,*editMenu,*projectMenu,*viewMenu;
    QHBoxLayout *transport,*tools;
    Button *play,*loop,*expand,*pencil,*rubber,*ghost,*undoButton,*redoButton,*copy;
    Button* views[4];
    QSpinBox* tempo;
    QComboBox *clips,*gridSnap;
    QLabel *time,*elapsed,*status=nullptr,*values;
    Browser* browser;
    Button* browseButton;
    bool browserOpen[4]={true,false,false,false};
    QTimer pulse;
    QWidget* peakDisplay;
    int level=0;
    QAction *undoAction,*redoAction;
    bool compact=false;
    void applyPreferences(const Preferences&);
    void settings();
    void signature(int tick);
    void buildMenus();
    void buildTransport(QBoxLayout*);
    void buildTools(QBoxLayout*);
    void changeView(View);
    void toggleBrowser();
    void select(int track,int slot);
    Clip& clip(){return song.tracks[track].clips[slot];}
    int tick() const{return clock.tick(sound.position());}
    void seek(int tick){sound.seek(clock.frame(tick));refresh();}
    void togglePlay();
    void stop();
    void preview(int pitch,int velocity);
    void refresh();
    void sync();
    void publish(bool keepTime=true);
    bool commit(const Song&);
    void edit(const std::function<void()>&);
    void undo(bool redo=false);
    void duplicate();
    void mute(int index);
    void automation(Target);
    void automationMenu(QWidget*,Target);
    void exportFile();
    void error(const QString&);
    bool save(bool choose=false);
    bool saveAs(const QString&);
    bool discard();
    void load(Song,QString path={});
    void openFile(QString path={});
    void closeEvent(QCloseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
};
std::filesystem::path pathOf(const QString&);
void ruler(QPainter&,QRect,int first,int length,const Meter&);
void cursorLine(QPainter&,QRect,int first,int length,int tick);
int smoke(const QString& dir);
}
