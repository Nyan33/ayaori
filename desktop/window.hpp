// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include "cursors.hpp"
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
struct Entry;
class Library;
class KinuEditor;

struct Pane:QWidget {
    Window& w;
    explicit Pane(Window& window):w(window){}
    virtual void sync(){update();}
};
struct Arrangement:Pane {
    using Pane::Pane;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    int resizeTrack=-1,resizeSlot=0,resizeLength=0;
    int left() const;
    int tickAt(int x) const;
    void mouseReleaseEvent(QMouseEvent*) override;
    QRect cell(int track,int slot) const;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
};
struct Roll:Pane {
    using Pane::Pane;
    struct Keys {
        int track=-1,base=60,pointer=0,preview=0;
        unsigned serial=0;
        std::array<int,13> typed{};
        std::array<unsigned char,128> owners{};
        std::shared_ptr<const VstBinding> binding;
        QString bundle;
        LiveMonitor::State state=LiveMonitor::State::Off;
    } keys;
    enum KeyOwner { Typing=1, PointerKey=2, PreviewKey=4 };
    bool armed() const { return keys.track>=0; }
    bool typing(QKeyEvent*,bool pressed);
    void keyReleaseEvent(QKeyEvent*) override;
    void keySource(int& source,int pitch,KeyOwner owner,int velocity);
    void releaseKeys();
    void previewKey(int pitch,int velocity);
    void showKeyRange();
    void paintLiveKey(QPainter&,QRect key,int pitch,bool black);
    int rows=25;
    struct Scroll {int pressY,base;};
    std::optional<Scroll> keyScroll;
    struct Pinch { double heightSpan,anchorPitch; };
    std::optional<Pinch> pinch;
    bool finger=false;
    bool event(QEvent*) override;
    int bases[3]={25,29,49};
    int activeSlide=-1;
    int selected=-1,velocity=96,length=4,step=1;
    enum Tool {Select,Draw,Erase,Glide};
    enum class Action {Move,Draw,Erase,Trim,Velocity,Copy,Slide};
    struct Drag {
        Action action;
        Clip original,draft;
        int track,slot,nextId;
        Note anchor;
        QPoint press;
#ifdef AYAORI_HAS_NOTE_SLIDES
        enum SlideOp { Add,Move,Resize } slideOp=Add;
        int slideIndex=-1;
#endif
    };
    Tool tool=Draw;
    Pointer hover=Pointer::Count;
    std::optional<Drag> drag;
    std::optional<Note> copied;
    bool seeking=false,ghost=true;
    int sourcePreview=-1;
    int sourceAt(QPoint) const;
    int localTime() const;
    int pitchAt(QPoint) const;
    int hit(QPoint,bool velocity=false) const;
    void changeTool(Tool);
    void updatePointer(QPoint);
    void cancel();
    void changeSelected(int deltaTick,int deltaPitch);
    void copySelected(bool cut);
    void paste();
    QRect gridRect() const;
    QRect noteRect(const Note&) const;
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void removeSelected();
#ifdef AYAORI_HAS_NOTE_SLIDES
    struct SlideHit { int note,index; bool edge; };
    bool canGlide() const;
    QRect slideRect(const Note&,int index) const;
    std::optional<SlideHit> hitSlide(QPoint) const;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void slideProperties(int note,int index);
    void updateSlideReadout(const Note&);
    void paintSlides(QPainter&,const Clip&);
    bool startSlide(QPoint,bool remove);
    void updateSlide(QPoint);
#endif
};
struct Lanes:Pane {
    explicit Lanes(Window&);
    QComboBox* groups;
    int group=0,available=-1;
    void sync() override;
    void switchGroup(int owner);
    int rows() const;
    Target targetAt(int i) const;
    std::optional<Automation> draft;
    int lane=-1,point=-1;
    QPointF keyPoint(int lane,Key key) const;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
};
struct Mixer:Pane {
    explicit Mixer(Window&);
    void sync() override;
    struct Surface;
    Surface* surface;
    void reset();
    bool cancelGesture();
    int selectedBus() const;
    void inspect(int bus,int insert=0);
    float peak(int bus,int channel) const;
    void resizeEvent(QResizeEvent*) override;
    void hideEvent(QHideEvent*) override;
    void showEvent(QShowEvent*) override;
};
struct Window final:QWidget {
    explicit Window(bool test=false,QString settingsFile={},QString folder={});
    ~Window() override;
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
    Button *play,*loop,*expand,*selectTool,*pencil,*rubber,*ghost,*undoButton,*redoButton,*copy;
    Button* views[4];
#ifdef AYAORI_HAS_NOTE_SLIDES
    Button* slide;
#endif
    QSpinBox* tempo;
    QComboBox *clips,*gridSnap;
    QLabel *time,*elapsed,*status=nullptr,*values;
    Browser* browser;
    Library* library;
    std::array<quint64,3> libraryTicket{};
    KinuEditor* instrumentEditor=nullptr;
    struct ExternalSlot {
        QString selectedBundle;
        std::optional<Song> source;
        SamplePtr audio;
        bool rendering=false;
    };
    std::array<ExternalSlot,3> vstSlots, vstFxSlots;
    Button* keyButton=nullptr;
    QAction* keyAction=nullptr;
    void toggleKeys();
    void stopKeys();
    void syncKeys();
    void keyHint();
    void chooseVst(int target=-1);
    void editVst(int target=-1);
    void chooseVstFx(int target=-1);
    void attachVstFx(int target,const QString& path);
    void refreshVstFx();
    ExternalAudio vstWetSnapshot() const;
    void setVstParameter(int target,quint32 id,double value);
    void attachVst(int target,const QString& path);
    void refreshVst();
    void rebuildLive(bool keepTime);
    Plan compileLive(const Song&) const;
    ExternalAudio vstSnapshot() const;
    void editKinu(int target);
    void syncKinu(bool close=false);
    void install(const Entry&,int target,int anchor=0,bool replace=false);
    void picker(bool effects,int target,int anchor=0,bool replace=false);
    Button *browseButton,*touchMenu;
    bool browserOpen[4]={true,false,false,false};
    QTimer pulse;
    QWidget* peakDisplay;
    int level=0;
    QAction *undoAction,*redoAction,*duplicateAction;
    bool compact=false;
    void applyPreferences(const Preferences&);
    void applyDensity();
    void arrangeTransport();
    void settings(bool openLibrary=false);
    void signature(int tick);
    void buildMenus();
    void buildTransport(QBoxLayout*);
    void buildTools(QBoxLayout*);
    void changeView(View);
    void toggleBrowser();
    void select(int track,int slot);
    Clip& clip(){return song.tracks[track].clips[slot];}
    int tick() const{return clock.tick(sound.position());}
    void seek(int tick){if(roll->armed())roll->releaseKeys();sound.seek(clock.frame(tick));refresh();}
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
int fxSmoke(const QString& dir);
int kinuSmoke(const QString& dir);
QString vstWorkerPath();
void liveSmoke(Window&,const QString& directory);
int vstSmoke(const QString& dir,const QString& module,const QString& effect);
int librarySmoke(const QString& dir);
#ifdef AYAORI_HAS_NOTE_SLIDES
int slidesSmoke(const QString& dir);
#endif
}
