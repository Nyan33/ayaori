// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "controls.hpp"
#include <QCursor>
#include "scale.hpp"
#include "timeline_view.hpp"
#include "sound.hpp"
#include "preferences.hpp"
#include "project.hpp"
#include <QComboBox>
#include <QMenuBar>
#include <QHash>
#include <QSet>
#include <QSplitter>
#include <QScrollBar>
#include <QTimer>
#include <QSpinBox>
#include <QPushButton>
#include <optional>
#include <unordered_set>

namespace ui {
using namespace ayaori;
enum class View {Arrange,Piano,Automation,Mixer};
enum class SettingsPage {Audio,Editing,Plugins,Samples,Theme};
class LoadMeter;
struct Window;
namespace native { struct Host; }
QString tonicName(int root,int mode,NoteLabels labels=NoteLabels::Automatic);
QString pitchLabel(int pitch,NoteLabels labels);
struct Browser;
struct Entry;
class Library;
class KinuEditor;
class EffectEditor;

struct Pane:QWidget {
    Window& w;
    explicit Pane(Window& window):w(window){}
    virtual void sync(){update();}
};
// An editing tool never owns a middle-button drag. Both editors use
// tick-precise horizontal navigation and keep their own vertical units.
struct TimelinePane:Pane {
    using Pane::Pane;
    TimelineView page{MaxSongTicks};
    struct Axis {
        int value;
        double unitsPerPixel;
        int width;
    };
    struct Hand {
        QPoint origin;
        int first,extent;
        double ticksPerPixel;
        Axis axis;
        bool moved=false;
    };
    std::optional<Hand> hand;
    void cancelHand();
    bool panEvent(QEvent*,bool busy);
    virtual Axis panAxis() const=0;
    virtual void setPanY(int)=0;
    virtual void pan(int)=0;
    virtual void updatePointer(QPoint,Qt::KeyboardModifiers)=0;
};
struct Arrangement:TimelinePane {
    explicit Arrangement(Window&);
    struct Row {
        int track;
        std::optional<Target> target;
    };
    struct RangeDrag {
        enum Kind {Select,Move,Start,End} kind;
        int anchor;
        Cycle draft;
        Qt::MouseButton button;
        bool moved=false;
    };
    struct CurveDrag {
        enum Kind {Move,Start,End,Point,Bend} kind;
        Automation original,draft;
        int anchor,point;
        bool moved=false,allowed=true;
    };
    QPushButton* addTrack;
    Button* addCurve;
    Button* selectClips;
    struct ClipRef {
        int track, index;
        bool audio;
        int id; // placement identity (track anchor for audio)
        bool operator==(const ClipRef&) const=default;
    };
    using ClipSet=std::vector<ClipRef>;
    ClipSet clips;
    struct ClipBox {QPoint start,last; bool additive; std::optional<ClipRef> toggle={};};
    std::optional<ClipBox> clipBox;
    struct GroupMove {
        std::unique_ptr<Song> before;
        int anchor,delta=0;
        bool valid=true;
        int trackDelta=0;
    };
    std::optional<GroupMove> groupMove;
    bool scrub=false;
    bool selectionGesture() const {return scrub || groupMove || clipBox;}
    bool clipSelected(const ClipRef&) const;
    QRect clipBounds(const ClipRef&) const;
    ClipSet clipsIn(QRect) const;
    bool selectionPress(QPoint,Qt::KeyboardModifiers);
    void selectionDraft(QPoint);
    void selectionRelease(QPoint);
    void drawSelection(QPainter&);
    bool applySelection(Song&,int delta,int trackDelta,ClipSet* moved=nullptr) const;
    Button* viewKey=nullptr;
    int rowZoom=0;
    void installViewMenu();
    QScrollBar *scroll,*horizontal;
    double scrollResidual=0.;
    int lastPlaying=-1;
    QPoint pointer;
    struct PlacementDrag {
        int track,slot,anchor;
        Placement original,draft;
        bool resize,moved=false,allowed=true;
    };
    std::optional<PlacementDrag> block;
    struct AudioHit {
        enum Kind {Body,Length,Bend} kind=Body;
        int index=-1,side=0;
        QPoint center;
    };
    struct AudioDrag {
        int track,anchor;
        AudioRegion original,draft;
        AudioHit hit;
        QPoint origin;
        int mate=-1;
        AudioFade other,paired;
        bool moved=false,allowed=true;
    };
    bool showFades=true;
    std::optional<AudioDrag> audioDrag;
    QRect audioRect(int track,int index=0) const;
    AudioHit audioHit(int track,QPoint) const;
    QPoint fadeHandle(int track,int index,int side,bool bend) const;
    std::vector<Row> rows;
    QPoint press;
    std::optional<RangeDrag> range;
    std::optional<CurveDrag> curve;
    int selectedId=0;
    int dropRow=-1,dropEntry=-1;
    QMetaObject::Connection dropRelease;
    int left() const;
    int head() const;
    int lineHeight() const;
    int span() const;
    int bottom() const;
    void bindTimeline();
    void syncTimeline();
    void pan(int first) override;
    Axis panAxis() const override;
    void setPanY(int) override;
    void ensureTime(int tick);
    void follow(int tick);
    void fitSong();
    void goToBar();
    int slotAt(int track,int x) const;
    bool placeAt(int track,int slot,Placement placement);
    enum class SpanEdit { Move, Extend, RepeatVisible };
    void adjustSpan(int track,int slot,SpanEdit edit);
    bool canRepeatVisible(int track,int slot) const;
    QString periodName(int track,int slot,int ticks) const;
    int tickAt(int x,int unit=Step) const;
    int xAt(int tick) const;
    int rowAt(int y) const;
    int rowFor(int track,std::optional<Target> target={}) const;
    QRect band(int row) const;
    QRect cell(int track,int slot) const;
    QRect automationRect(int id) const;
    QPoint automationPoint(int id,const Key& key) const;
    void sync() override;
    void reveal(int track,int id=0);
    void cancel();
    void chooseAutomation(int track,int first=-1);
    void editCycle(Cycle);
    void removeSelected();
    bool event(QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dragLeaveEvent(QDragLeaveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
private:
    void drawAudio(QPainter&,int track);
    void audioMenu(QMenu&,int track,QPoint);
    void beginAudio(int track,QPoint);
    void draftAudio(QPoint,Qt::KeyboardModifiers);
    void finishAudio(Qt::KeyboardModifiers);
    void drawClip(QPainter&,const Track&,int track,int slot);
    void drawAutomation(QPainter&,const Automation&,QRect);
    void drawRuler(QPainter&);
    void updatePointer(QPoint,Qt::KeyboardModifiers) override;
    void trackMenu(int track,int first,QPoint screen);
    void curveMenu(const Automation&,QPoint);
    int hitPoint(const Automation&,QPoint) const;
    int hitBend(const Automation&,QPoint) const;
    void updateDraft(QPoint,Qt::KeyboardModifiers);
    void beginCurve(const Automation&,QPoint);
    void changePoint(Automation&,int,QPoint,Qt::KeyboardModifiers) const;
    QRect muteRect(int row) const;
};
struct Roll:TimelinePane {
    using TimelinePane::TimelinePane;
    struct Keys {
        int track=-1,base=60,pointer=0,preview=0;
        unsigned serial=0;
        std::array<int,13> typed{};
        std::array<unsigned char,128> owners{};
        std::shared_ptr<const VstBinding> binding;
        std::shared_ptr<const AyBinding> nativeBinding;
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
    std::array<int,devices::Master> bases=[] {
        std::array<int,devices::Master> rows{};
        rows.fill(49);rows[0]=25;rows[1]=29;
        return rows;
    }();
    Scale scale() const;
    void fitPitchRange(int track,int slot,bool reset);
    // One expression lane at a time; velocity is always available, while
    // balance and tuning must be supported by this particular instrument.
    enum class NoteLane { Velocity, Pan, Fine };
    NoteLane lane=NoteLane::Velocity;
    bool velocityLane=true,tallLane=false;
    Button* viewKey=nullptr;
    void installViewMenu();
    void syncView();
    QString laneTitle(bool compact=false) const;
    QString laneText(const Note&) const;
    int laneY(const Note&) const;
    void editLane(Note&,QPoint,Qt::KeyboardModifiers);
    QString hoverText(QPoint) const;
    void drawEditHint(QPainter&) const;
    int activeSlide=-1;
    int selected=-1,velocity=96;
    int snapTicks(int local=0) const;
    int noteTickAt(int x,bool freeTime=false) const;
    // Editing defaults belong to the phrase, not the last unrelated track.
    std::array<std::array<int,2>,devices::Master> lengths{};
    int referenceTick=-1;
    bool fullLength=false;
    // Independent of the transport, arrangement viewport and repeat marker.
    QScrollBar* horizontal=nullptr;
    int pageClip=-1,lastPlaying=-1;
    double residual=0;
    bool customZoom=false;
    void bindTimeline();
    void syncTimeline();
    void pan(int localTick) override;
    Axis panAxis() const override;
    void setPanY(int) override;
    void revealTime(int localTick);
    void revealNotes(int localTick);
    void followTime();
    void goToBar();
    void fitSource();
    int xAt(int localTick) const;
    int contentEnd() const;
    bool extendThrough(int end,bool wholeBar=true);
    int spanTicks() const;
    int cellAt(int x) const;
    struct Passage {
        int origin,first,end,index,count;
        bool placed() const {return first<end;}
    };
    Passage passage() const;
    struct Guide {int track,tick,length,pitch;};
    std::vector<Guide> guides;
    void refreshGuides();
    QString pitchName(int pitch) const;
    bool gesture() const {
        return hand || drag || marquee || seeking || keyScroll || pinch || sourcePreview>0 || keys.pointer;
    }
    enum Tool {Select,Draw,Erase,Glide};
    enum class Action {Move,Draw,Erase,Trim,Velocity,Copy,Slide};
    struct Drag {
        Action action;
        Clip original,draft;
        int track,slot,nextId;
        Note anchor;
        QPoint press;
        QPoint last=press;
        int pageOnPress=0;
        // Indices into original/draft stay stable while dragging a motif.
        struct Companion { size_t from,to; };
        std::vector<Companion> linked{};
        int copyOrigin=-1;
#ifdef AYAORI_HAS_NOTE_SLIDES
        enum SlideOp { Add,Move,Resize } slideOp=Add;
        int slideIndex=-1;
#endif
    };
    Tool tool=Draw;
    std::optional<Drag> drag;
    void updateThumbnail() const;
    // The single-note anchor remains compatible with editing an individual
    // slide. A marquee is only a preview until release, so Escape/focus loss
    // can restore the old selection without touching history or the song.
    struct Marquee {
        QPoint origin,last;
        bool additive=false;
        QRect area() const { return QRect(origin,last).normalized(); }
    };
    std::optional<Marquee> marquee;
    int colorGroup=0;
    void syncGroupKey();
    void setColorGroup(int group,bool recolor);
    std::unordered_set<int> selectionIds;
    std::vector<Note> copied;
    bool chosen(int id) const {
        return selected==id || (selected>=0 && selectionIds.contains(selected) && selectionIds.contains(id));
    }
    bool highlighted(const Note&) const;
    void readySelection();
    void selectNotes(std::unordered_set<int> ids);
    void selectAllNotes();
    void duplicateNotes();
    void insertNotes(const std::vector<Note>&,int);
    std::vector<Note> chosenNotes() const;
    bool seeking=false,ghost=true;
    int sourcePreview=-1;
    int sourceAt(QPoint) const;
    int localTime() const;
    int pitchAt(QPoint) const;
    int hit(QPoint,bool velocity=false) const;
    void changeTool(Tool);
    void updatePointer(QPoint,Qt::KeyboardModifiers modifiers=Qt::NoModifier) override;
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
    void paintSlides(QPainter&,const Clip&);
    bool startSlide(QPoint,bool remove);
    void updateSlide(QPoint);
#endif
};
struct Mixer:Pane {
    explicit Mixer(Window&);
    void sync() override;
    struct Surface;
    Surface* surface;
    void reset();
    bool cancelGesture();
    int selectedBus() const;
    int selectedInsert() const;
    void inspect(int bus,int insert=0);
    void openSource(int track);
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
    std::unique_ptr<native::Host> ay;
    QString file;
    QTimer projectTimer;
    quint64 projectEpoch=0;
    bool projectBackupBusy=false;
    std::shared_ptr<const Song> lastBackup;
    QHash<QString,QString> linkedProjectFiles;
    QSet<QString> missingProjectBanks;
    int track=2,slot=0;
    View mode=View::Arrange;
    View beforeMixer=View::Arrange;
    bool tabTraversal=false;
    bool eventFilter(QObject*,QEvent*) override;
    Arrangement* arrange;
    Roll* roll;
    Mixer* mixer;
    QWidget *rollBox,*workspace;
    QSplitter *split,*body;
    QMenuBar* menus;
    QMenu *fileMenu,*editMenu,*addMenu,*optionsMenu,*projectMenu,*viewMenu;
    QAction* autoCrossfadeAction=nullptr;
    LoadMeter* audioMeter;
    QHBoxLayout *transport,*tools;
    std::array<QSpacerItem*,4> railGaps{};
    Button *play,*loop,*metronome,*followPlayhead,*selectTool,*pencil,*rubber,*ghost,*scaleSnap;
    Button* views[4]{};
#ifdef AYAORI_HAS_NOTE_SLIDES
    Button* slide;
#endif
    QSpinBox* tempo;
    QComboBox *gridSnap,*scaleRoot,*scaleMode;
    QLabel *time,*elapsed,*phraseTitle;
    Notice *status=nullptr;
    Browser* browser;
    Library* library;
    std::array<quint64,devices::Master> libraryTicket{};
    KinuEditor* instrumentEditor=nullptr;
    // Owned by the window. An insert ID is stable only inside its bus.
    QList<EffectEditor*> effectEditors;
    void editEffect(int target,int id,bool armAutomation=false);
    void syncEffects(bool close=false);
    bool cancelEffectGesture();
    void feedEffects(const devices::Meters&);
    void midiOutPort(int target);
    struct ExternalSlot {
        QString selectedBundle;
        std::shared_ptr<const Song> source;
        SamplePtr audio;
        bool rendering=false;
    };
    std::array<ExternalSlot,devices::Master> vstSlots, vstFxSlots;
    Button* keyButton=nullptr;
    QAction* keyAction=nullptr;
    void toggleKeys();
    void stopKeys();
    void syncKeys();
    void keyHint();
    // Session-local approvals, keyed by class + binary identity. Never load a
    // path from a project; undo may restore an already-approved instrument.
    QHash<QString,QString> trustedVst;
    void chooseVst(int target=-1);
    void editVst(int target=-1,bool armAutomation=false);
    void chooseVstFx(int target=-1);
    void attachVstFx(int target,const QString& path,QString classId={},bool replace=false);
    void refreshVstFx();
    ExternalAudio vstWetSnapshot() const;
    void setVstParameter(int target,quint32 id,double value);
    void attachVst(int target,const QString& path,QString classId={},bool replace=false,QString name={});
    void refreshVst();
    void rebuildLive(bool keepTime);
    Plan compileLive(const Song&) const;
    ExternalAudio vstSnapshot() const;
    void editKinu(int target);
    void syncKinu(bool close=false);
    void install(const Entry&,int target,int anchor=0,bool replace=false,bool relink=false,int audioTick=-1);
    void picker(bool effects,int target,int anchor=0,bool replace=false,bool vstOnly=false);
    Button *browseButton,*touchMenu,*toolbarAutomation;
    bool browserOpen[4]={true,false,false,false};
    QAction* splitPiano=nullptr;
    QTimer pulse;
    int meterTail=0;
    QAction *undoAction,*redoAction,*duplicateAction,*selectNotesAction,*duplicateNotesAction;
    bool compact=false;
    void applyPreferences(const Preferences&);
    void applyDensity();
    void arrangeTransport();
    void settings(SettingsPage page=SettingsPage::Audio);
    void signature(int tick);
    void buildMenus();
    void buildTransport(QBoxLayout*);
    void buildTools(QBoxLayout*);
    Button* colorKey=nullptr;
    void addGroupKey(QBoxLayout*);
    void syncRollTools();
    void changeView(View,int at=-1);
    void toggleBrowser();
    void select(int track,int slot);
    int freeTrack() const {return song.freeTrack();}
    void activateTrack(int target,const QString& name);
    QString trackTitle(int target) const;
    bool addInstrument();
    void newProject();
    Clip& clip(){return song.tracks[track].clips[slot];}
    int tick() const{return clock.tick(sound.position());}
    void seek(int tick);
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
    int placeAutomation(Target,int lane=-1,int first=-1,int end=-1,const ControlInfo* supplied=nullptr);
    int captureParameter(ControlKey,const ControlInfo&);
    void toolbarAutomationAction(bool choose);
    void showAutomationMenu(QPoint global,Target target,std::function<void()> exact={});
    void controlMenu(QWidget*,ControlKey);
    void editAutomation(int clipId,int point=0);
    void removeAutomation(int clipId);
    void automationMenu(QWidget*,Target);
    void exportFile();
    void projectInfo();
    void showInfoCard();
    void showMissingAssets();
    bool missingTrack(int t) const;
    void error(const QString&);
    bool save(bool choose=false);
    bool saveAs(const QString&);
    bool saveProjectFolder(const QString& parent,const QString& name,bool backup,bool collect);
    void backupProject();
    void syncProjectBackup();
    void loadProjectStorage();
    bool missingBank(int track) const;
    bool missingSoundFont(int track) const;
    bool relinkAudio(const SamplePtr& item,const QString& path);
    bool relinkSoundFont(int track,const QString& path);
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
int audioClipSmoke(const QString& dir);
int projectBrowserSmoke(const QString& dir);
int projectTransferSmoke(const QString& dir);
int projectStorageSmoke(const QString& dir);
int portableBankSmoke(const QStringList& args);
int playlistDropSmoke(const QString& dir);
int fxSmoke(const QString& dir);
int fxWindowsSmoke(const QString& dir);
int pianoRangeSmoke(const QString& dir);
int chromeSmoke(const QString& dir);
int kinuSmoke(const QString& dir);
QString vstWorkerPath();
void liveSmoke(Window&,const QString& directory);
int vstSmoke(const QString& dir,const QString& module,const QString& effect);
int librarySmoke(const QString& dir);
#ifdef AYAORI_HAS_NOTE_SLIDES
int slidesSmoke(const QString& dir);
#endif
}
