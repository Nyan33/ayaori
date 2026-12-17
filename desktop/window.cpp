// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "project_folders.hpp"
#include "audio_clip_view.hpp"
#include "audio_editor.hpp"
#include "ay_host.hpp"
#include "load_meter.hpp"
#include "channels.hpp"
#include "library.hpp"
#include "catalog_view.hpp"
#include "browser.hpp"
#include "project_browser.hpp"
#include <QAbstractItemView>
#include <QApplication>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QCloseEvent>
#include <QFileDialog>
#include <QKeyEvent>
#include <QInputDialog>
#include <QLineEdit>
#include <QMouseEvent>
#include <QMessageBox>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStyleOptionMenuItem>
#include <algorithm>
#include <cmath>

namespace ui {
std::filesystem::path pathOf(const QString& path) {
#ifdef _WIN32
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(path.toUtf8().constData());
#endif
}
Window::Window(bool test,QString settingsFile,QString folder):testing(test),settingsPath(settingsFile),sound(test) {
    if(!testing && settingsPath.isEmpty())
        settingsPath=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)+"/preferences.json";
    ay=std::make_unique<native::Host>(*this);
    setMinimumSize(820,512);
    auto top=column(this);
    buildTransport(top);
    body=new QSplitter(Qt::Horizontal);
    body->setHandleWidth(3);
    body->setChildrenCollapsible(false);
    top->addWidget(body,1);
    workspace=new QWidget;
    if(folder.isEmpty()){
        folder=test?QFileInfo(settingsFile).absolutePath():QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
        if(!QFileInfo(folder).isDir())folder=test?QDir::tempPath():QDir::homePath();
    }
    library=new Library(this,{QFileInfo(vstWorkerPath()).isExecutable(),!testing});
    browser=new Browser(*this,folder);
    body->addWidget(browser);body->addWidget(workspace);
    body->setStretchFactor(0,0);body->setStretchFactor(1,1);
    body->setSizes({235,1200});
    auto stack=column(workspace);
    split=new QSplitter(Qt::Vertical);split->setHandleWidth(5);split->setChildrenCollapsible(false);
    stack->addWidget(split,1);
    arrange=new Arrangement(*this);arrange->setObjectName("arrangement");arrange->setMinimumHeight(155);
    arrange->setAcceptDrops(true);arrange->setMouseTracking(true);
    arrange->setAccessibleName("Drop a WAV on an audio track to layer clips. Drag the triangles to fade or the circles to bend. Double-click audio to edit its waveform. Click the ruler to seek. Ctrl-drag to loop. Ctrl-drag a box to select clips. Double-click a pattern for piano roll or an automation clip for points.");
    arrange->setFocusPolicy(Qt::StrongFocus);
    split->addWidget(arrange);
    rollBox=new QWidget;auto bottom=column(rollBox);buildTools(bottom);
    roll=new Roll(*this);roll->setObjectName("roll");roll->setMinimumHeight(240);
    roll->setAccessibleName("Piano roll");roll->setMouseTracking(true);roll->setFocusPolicy(Qt::StrongFocus);
    for(auto* action:{selectNotesAction,duplicateNotesAction}){
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        roll->addAction(action);
    }
    bottom->addWidget(roll,1);
    roll->installViewMenu();
    roll->bindTimeline();bottom->addWidget(roll->horizontal);
    split->addWidget(rollBox);
    split->setSizes({226,620});
    mixer=new Mixer(*this);mixer->setObjectName("mixer");
    stack->addWidget(mixer,1);
    // Mixer strips and slots can take focus or be created after startup.
    // A parent filter alone never sees Tab consumed by those controls.
    qApp->installEventFilter(this);
    status=new Notice(this);
    connect(&pulse,&QTimer::timeout,this,[this]{
        sound.collect();
        if(roll->armed() && !roll->keys.nativeBinding && roll->keys.state!=sound.liveKeys.state())syncKeys();
        if(sound.playing()||play->isChecked())refresh();
        else {
            if(sound.getPeak()>0)meterTail=60;
            if(meterTail>0){ --meterTail; if(mixer->isVisible())mixer->sync(); }
        }
    });
    pulse.start(33);
    projectTimer.setInterval(30*60*1000);
    projectTimer.setTimerType(Qt::PreciseTimer);
    connect(&projectTimer,&QTimer::timeout,this,&Window::backupProject);
    applyPreferences(readPreferences(settingsPath));
    newProject();
}
Window::~Window(){
    qApp->removeEventFilter(this);
    // QWidget would hide the children after this object's sound member was
    // destroyed. Browser and mixer hide handlers must run while it is alive.
    pulse.stop();syncEffects(true);syncKinu(true);
    hide();sound.stop();ay.reset();
    delete body;
}
namespace {
// QLineEdit normally selects the word under the pointer. The unit is a
// display suffix, not editable content, so always select just the number.
class TempoBox final : public QSpinBox {
public:
    TempoBox(){lineEdit()->installEventFilter(this);}
private:
    bool selectTempo(QMouseEvent* e){
        if(e->button()!=Qt::LeftButton || isReadOnly())return false;
        setFocus(Qt::MouseFocusReason);
        lineEdit()->setSelection(prefix().size(),cleanText().size());
        e->accept();
        return true;
    }
    bool eventFilter(QObject* object,QEvent* event) override{
        if(object==lineEdit() && event->type()==QEvent::MouseButtonDblClick &&
                selectTempo(static_cast<QMouseEvent*>(event)))return true;
        return QSpinBox::eventFilter(object,event);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override{
        if(!selectTempo(e))QSpinBox::mouseDoubleClickEvent(e);
    }
};

// Keep QMenuBar's real actions, layout, mnemonics, accessibility and popup
// tracking. Only replace its surface, using the same switches as playback.
class KeyMenuBar final : public QMenuBar {
public:
    KeyMenuBar(){
        setNativeMenuBar(false);
        setFont(type(13));
        setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        setCursor(Qt::ArrowCursor);
        setAccessibleName("Main menu");
        setTouchSize(false);
    }
    void setTouchSize(bool touch){
        const int h=touch?44:32;
        const int space=std::max(0,h-fontMetrics().size(Qt::TextSingleLine|Qt::TextShowMnemonic,"Mg").height());
        // Layout uses the same hit rectangles as painting and keyboard focus.
        setStyleSheet(QString("QMenuBar::item {background:transparent; border:none;"
                              "padding:%1px %2px %3px %2px;}")
                      .arg(space/2).arg(touch?18:15).arg(space-space/2));
        setFixedHeight(h);
    }
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);
        drawKeyWell(p,rect());
        for(auto* action:actions()){
            if(!action->isVisible() || action->isSeparator())continue;
            QStyleOptionMenuItem option;
            initStyleOption(&option,action);
            const auto key=actionGeometry(action);
            if(key.isEmpty() || !rect().contains(key.center()))continue;
            const bool enabled=option.state & QStyle::State_Enabled;
            const bool selected=enabled && (option.state & QStyle::State_Selected);
            const bool down=enabled && ((option.state & QStyle::State_Sunken) ||
                                        (action->menu() && action->menu()->isVisible()));
            const bool focus=selected && hasFocus();
            // The common rim is continuous across the entire menu. There
            // are no miniature walls or per-sprite lips between actions.
            const int l=key.left()<=1?3:1,r=key.right()>=width()-2?3:1;
            drawKeycap(p,key.adjusted(l,2,-r,-2),down,false,selected,focus);
            const bool hints=hasFocus() || (QApplication::keyboardModifiers() & Qt::AltModifier);
            const int flags=Qt::AlignCenter|Qt::TextSingleLine|Qt::TextShowMnemonic|
                            (hints?0:Qt::TextHideMnemonic);
            auto caption=key.translated(0,int(down)-1);
            p.setPen(ink.lightness()<128?QColor(255,255,255,140):QColor(0,0,0,135));
            p.drawText(caption.translated(0,1),flags,option.text);
            p.setPen(!enabled?low:down?amber:selected || ink.lightness()<128?ink:QColor("#dee2e8"));
            p.drawText(caption,flags,option.text);
        }
    }
};
}
void Window::buildMenus() {
    menus=new KeyMenuBar;
    fileMenu=menus->addMenu("&File");
    fileMenu->addAction("&New project",QKeySequence::New,this,[this]{if(discard())newProject();});
    fileMenu->addAction("&Open…",QKeySequence::Open,this,[this]{openFile();});
    fileMenu->addAction("Open demo",this,[this]{if(discard())load(demo());});
    fileMenu->addSeparator();
    fileMenu->addAction("&Save",QKeySequence::Save,this,[this]{save();});
    fileMenu->addAction("Save &as…",QKeySequence::SaveAs,this,[this]{save(true);});
    fileMenu->addSeparator();
    fileMenu->addAction("&Export audio or MIDI…",QKeySequence("Ctrl+Shift+R"),this,[this]{exportFile();})->setObjectName("fileExport");
    fileMenu->addSeparator();
    fileMenu->addAction("Quit",QKeySequence("Ctrl+Q"),this,[this]{close();});
    editMenu=menus->addMenu("&Edit");
    undoAction=editMenu->addAction("&Undo",QKeySequence::Undo,this,[this]{undo();});
    redoAction=editMenu->addAction("&Redo",this,[this]{undo(true);});
    redoAction->setShortcuts({QKeySequence("Ctrl+Y"),QKeySequence("Ctrl+Shift+Z")});
    editMenu->addSeparator();
    selectNotesAction=editMenu->addAction("Select all notes",QKeySequence::SelectAll,this,[this]{roll->selectAllNotes();});
    selectNotesAction->setObjectName("selectAllNotes");
    duplicateNotesAction=editMenu->addAction("Duplicate selected notes",QKeySequence("Ctrl+D"),this,[this]{roll->duplicateNotes();});
    duplicateNotesAction->setObjectName("duplicateNotes");
    editMenu->addAction("Copy notes",QKeySequence::Copy,this,[this]{if(roll->isVisible())roll->copySelected(false);});
    editMenu->addAction("Cut notes",QKeySequence::Cut,this,[this]{if(roll->isVisible())roll->copySelected(true);});
    editMenu->addAction("Paste notes at playhead",QKeySequence::Paste,this,[this]{if(roll->isVisible())roll->paste();});
    duplicateAction=editMenu->addAction("Duplicate clip into other slot",QKeySequence("Ctrl+D"),this,[this]{duplicate();});
    editMenu->addAction("Delete selection",QKeySequence::Delete,this,[this]{
        if(roll->isVisible() && !arrange->hasFocus())roll->removeSelected();
        else if(arrange->isVisible())arrange->removeSelected();
    });
    addMenu=menus->addMenu("&Add");
    auto* add=addMenu->addAction("Add &Plug-in…",QKeySequence("Ctrl+Shift+T"),this,[this]{addInstrument();});
    add->setObjectName("addInstrumentTrack");
    auto* audio=addMenu->addAction("&Audio clip…",this,[this]{importAudio(*this,tick());});
    audio->setObjectName("addAudioClip");
    connect(addMenu,&QMenu::aboutToShow,this,[this,audio]{audio->setEnabled(freeTrack()>=0);});
    // Internal MIDI routing is deliberately not a synthesizer result.
    auto* midi=addMenu->addAction("&MIDI Out",this,[this]{
        const int target=freeTrack();
        if(target>=0)install({"midi-out","MIDI Out","Routing",{},{},Role::Instrument,Device::MidiOut,{}},target);
    });
    midi->setObjectName("addMidiOut");
    connect(addMenu,&QMenu::aboutToShow,this,[this,midi]{midi->setEnabled(freeTrack()>=0);});
    optionsMenu=menus->addMenu("&Options");
    auto option=[&](QString label,SettingsPage page){
        auto* action=optionsMenu->addAction(label,this,[this,page]{settings(page);});
        action->setAutoRepeat(false);
        return action;
    };
    option("&Audio settings…",SettingsPage::Audio)->setShortcut(QKeySequence("Ctrl+,"));
    option("&Editing…",SettingsPage::Editing);
    option("&Plug-in folders…",SettingsPage::Plugins);
    option("&Sample folders…",SettingsPage::Samples);
    option("&Theme…",SettingsPage::Theme);
    viewMenu=menus->addMenu("&View");
    QString names[]={"Arrangement","Piano roll","Show automation clip","Mixer"};
    for(int i=0;i<4;i++)viewMenu->addAction(names[i],QKeySequence(Qt::Key_F6+i),this,[this,i]{
        changeView(mode==View(i)?View::Arrange:View(i));
    });
    viewMenu->addSeparator();
    viewMenu->addAction("File browser",QKeySequence("Ctrl+B"),this,[this]{toggleBrowser();});
    splitPiano=viewMenu->addAction("Show arrangement above piano roll");
    splitPiano->setObjectName("splitPiano");
    splitPiano->setCheckable(true);
    connect(splitPiano,&QAction::toggled,this,[this]{if(mode==View::Piano)changeView(mode);});
    viewMenu->addSeparator();
    viewMenu->addAction("Go to bar…",QKeySequence("Ctrl+G"),this,[this]{if(mode==View::Piano)roll->goToBar();else arrange->goToBar();})->setObjectName("goToBar");
    viewMenu->addAction("Fit timeline",QKeySequence("Ctrl+0"),this,[this]{
        if(mode==View::Piano){roll->fitSource();return;}
        if(mode!=View::Arrange)changeView(View::Arrange);
        arrange->fitSong();
    })->setObjectName("fitArrangement");
    projectMenu=menus->addMenu("&Project");
    projectMenu->addAction("Project &Info…",QKeySequence(Qt::Key_F11),this,[this]{projectInfo();})->setObjectName("projectInfo");
    projectMenu->addAction("Missing files and plug-ins…",this,[this]{showMissingAssets();})->setObjectName("projectMissing");
    projectMenu->addAction(add); // share the existing shortcut, not a duplicate binding
    ay->menu(projectMenu);
    auto* vst=projectMenu->addMenu("VST3");
    vst->setObjectName("vstMenu");
    vst->addAction("Attach / relink instrument…",this,[this]{chooseVst();});
    auto* parameters=vst->addAction("Instrument parameters…",this,[this]{editVst();});
    keyAction=projectMenu->addAction("Play on typing keyboard",QKeySequence("Ctrl+K"),this,[this]{toggleKeys();});
    keyAction->setCheckable(true);
    keyAction->setAutoRepeat(false);
    keyAction->setObjectName("liveVstKeys");
    // Clearing a new source used to reveal whichever historical generator
    // happened to own this numerical slot. Only restore an actual backing
    // source. Otherwise keep the current sound until a replacement succeeds.
    auto hasBacking=[this]{
        const auto& channel=song.tracks[track];
        return channel.generator>=0 || channel.sample.data || song.rack.instruments[track].enabled;
    };
    auto* detachInstrument=vst->addAction("Replace instrument…",this,[this,hasBacking]{
        if(!song.tracks[track].external.binding)return;
        if(!hasBacking()){picker(false,track);return;}
        edit([this]{song.tracks[track].external={};});
    });
    detachInstrument->setObjectName("vstChangeSource");
    vst->addSeparator();
    auto* attachFx=vst->addAction("Attach / relink effect…",this,[this]{chooseVstFx();});
    auto* mixFx=vst->addAction("Effect mix…",this,[this]{
        if(!song.tracks[track].externalFx.source.binding)return;
        bool ok=false;const int n=QInputDialog::getInt(this,"VST3 effect","Mix (%)",song.tracks[track].externalFx.mix,0,100,1,&ok);
        if(ok)edit([&]{song.tracks[track].externalFx.mix=n;});
    });
    auto* bypassFx=vst->addAction("Bypass effect",this,[this]{
        if(song.tracks[track].externalFx.source.binding)edit([&]{auto& fx=song.tracks[track].externalFx;fx.bypass=!fx.bypass;});
    });
    bypassFx->setCheckable(true);
    auto* detachFx=vst->addAction("Detach effect",this,[this]{
        if(song.tracks[track].externalFx.source.binding)edit([&]{song.tracks[track].externalFx={};});
    });
    connect(vst,&QMenu::aboutToShow,this,[=,this]{
        const auto& channel=song.tracks[track];
        parameters->setEnabled(channel.external.binding && !vstSlots[track].selectedBundle.isEmpty());
        detachInstrument->setEnabled(bool(channel.external.binding));
        detachInstrument->setText(hasBacking()?"Detach instrument":"Replace instrument…");
        attachFx->setEnabled(channel.active);
        for(auto* action:{mixFx,bypassFx,detachFx})action->setEnabled(bool(channel.externalFx.source.binding));
        bypassFx->setChecked(channel.externalFx.bypass);
    });
    auto* automate=projectMenu->addMenu("Create automation clip");
    automate->addAction("Tempo",this,[this]{automation(Tempo);});
    auto* gain=automate->addAction("Track gain",this,[this]{automation({Param::Gain,track+1});});
    auto* mute=automate->addAction("Track mute",this,[this]{automation({Param::Mute,track+1});});
    connect(automate,&QMenu::aboutToShow,this,[this,gain,mute]{
        gain->setEnabled(song.tracks[track].active);
        mute->setEnabled(song.tracks[track].active);
    });
    projectMenu->addSeparator();
    projectMenu->addAction("Project settings…",QKeySequence("Alt+Return"),this,[this]{signature(0);});
    projectMenu->addAction("Time signature at playhead…",this,[this]{signature(tick());});
    autoCrossfadeAction=projectMenu->addAction("Auto crossfade");
    autoCrossfadeAction->setObjectName("autoCrossfade");
    autoCrossfadeAction->setCheckable(true);
    autoCrossfadeAction->setToolTip("Crossfade overlapping audio clips on the same track. Off removes automatic transitions, not manual fades.");
    connect(autoCrossfadeAction,&QAction::triggered,this,[this](bool on){
        if(song.autoCrossfade==on)return;
        arrange->cancel();
        edit([&]{song.autoCrossfade=on;});
    });
    auto* sampleMenu=projectMenu->addMenu("Sample");
    auto rootKey=sampleMenu->addAction("Sample root note…",this,[this]{
        auto& sample=song.tracks[track].sample;
        if(!sample.data)return;
        QStringList notes;
        for(int i=24;i<=95;++i)notes.append(pitchLabel(i,prefs.noteLabels));
        bool ok=false;
        auto name=QInputDialog::getItem(this,"Sample root",trackTitle(track)+" plays unpitched at:",
                                        notes,sample.rootKey-24,false,&ok);
        if(ok)edit([&]{sample.rootKey=24+int(notes.indexOf(name));});
    });
    auto hasPatch=[this]{
        const auto& instrument=song.rack.instruments[track];
        return instrument.font || instrument.kinu;
    };
    auto reset=sampleMenu->addAction("Replace instrument…",this,[this,hasPatch]{
        const auto& channel=song.tracks[track];
        if(!channel.sample.data || channel.external.binding || song.rack.instruments[track].enabled)return;
        if(channel.generator<0 && !hasPatch()){picker(false,track);return;}
        edit([&]{
            song.tracks[track].sample={};
            if(hasPatch())song.rack.instruments[track].enabled=true;
        });
    });
    reset->setObjectName("sampleChangeSource");
    connect(projectMenu,&QMenu::aboutToShow,this,[this,sampleMenu,rootKey,reset,hasPatch]{
        const auto& slot=song.tracks[track].sample;
        sampleMenu->menuAction()->setVisible(slot.data && !slot.region && !song.tracks[track].external.binding &&
                                           !song.rack.instruments[track].enabled);
        rootKey->setText(slot.data?trackTitle(track)+" sample root: "+pitchLabel(slot.rootKey,prefs.noteLabels)+"…":"Sample root note…");
        reset->setText(song.tracks[track].generator>=0 || hasPatch()?
                       "Restore previous instrument":"Replace instrument…");
    });
    for(auto key:{Qt::Key_Space,Qt::Key_Home,Qt::Key_Escape}){
        auto s=new QShortcut(QKeySequence(key),this);
        connect(s,&QShortcut::activated,this,[this,key]{
            if(key==Qt::Key_Escape){
                if(roll->hand){roll->cancelHand();return;}
                if(arrange->hand){arrange->cancelHand();return;}
                if(arrange->selectionGesture()){arrange->cancel();return;}
                if(roll->gesture()){roll->cancel();return;}
                if(roll->armed()){stopKeys();return;}
                if(mixer->cancelGesture())return;
                changeView(View::Arrange);
            }
            if(key==Qt::Key_Home)seek(0);
            if(key==Qt::Key_Space)togglePlay();
        });
    }
}
void Window::buildTransport(QBoxLayout* box){
    transport=row(bar(box,50),5);
    const auto gap=[this](QHBoxLayout* row,int i){
        railGaps[i]=new QSpacerItem(0,0,QSizePolicy::Fixed,QSizePolicy::Minimum);
        row->addSpacerItem(railGaps[i]);
    };
    // Keep transport centred independently of menu width. At smaller sizes
    // collapse the menu into one key before hiding any editing action.
    auto left=new QWidget; auto libraryRow=row(left);
    transport->addWidget(left,1);
    buildMenus();
    libraryRow->addWidget(menus);
    touchMenu=button(libraryRow,G::More,"Main menu",[]{},40,true);
    auto popup=new QMenu(touchMenu);
    for(auto* action:menus->actions())popup->addAction(action);
    touchMenu->setPopupMode(QToolButton::InstantPopup);touchMenu->setMenu(popup);
    touchMenu->hide();
    libraryRow->addStretch();
    auto* player=new KeyBank("transportBank");
    transport->addWidget(player);
    auto home=button(player->keys,G::Home,"Go to start\tHome",[this]{seek(0);},40,true);
    auto halt=button(player->keys,G::Stop,"Stop and return to start",[this]{stop();},40,true);
    play=button(player->keys,G::Play,"Play / pause\tSpace",[this]{togglePlay();},42,true);
    play->setCheckable(true);play->setObjectName("play");
    loop=button(player->keys,G::Loop,"Loop selection • Ctrl-drag the ruler to set the range",[this]{
        const Song before=song;
        song.setLoopEnabled(loop->isChecked());
        if(before!=song)history.commit(before);
        sound.loop(song.loopEnabled());loop->setChecked(sound.looping());sync();
    },40,true);
    loop->setObjectName("loop");
    loop->setCheckable(true);loop->setChecked(true);halt->setObjectName("stop");home->setObjectName("start");
    metronome=button(player->keys,G::Metronome,"Metronome · monitor only",
        [this]{sound.metronome(metronome->isChecked());},40,true);
    metronome->setObjectName("metronome");metronome->setCheckable(true);
    followPlayhead=button(player->keys,G::Follow,"Follow playhead",
        [this]{refresh();},40,true);
    followPlayhead->setObjectName("followPlayhead");followPlayhead->setCheckable(true);
    gap(transport,0);
    auto display=new QWidget;display->setObjectName("timeDisplay");
    display->setStyleSheet("#timeDisplay{background:palette(base); border-radius:4px; border:1px solid palette(shadow);}");
    display->setFixedHeight(34);auto d=row(display,0,12);d->setContentsMargins(12,0,12,0);
    time=label(d,"00.00.00",ink,17,true,true);// A stable width keeps the transport still when the bar number grows.
    time->setMinimumWidth(time->fontMetrics().horizontalAdvance("32769.32.16")+2);
    elapsed=label(d,"00:00.000",dim,13,false,true);elapsed->setMinimumWidth(elapsed->fontMetrics().horizontalAdvance("136:32.000")+2);
    transport->addWidget(display);
    gap(transport,1);
    tempo=new TempoBox;tempo->setRange(60,200);tempo->setSuffix(" BPM");
    tempo->setFont(type(14,true,true));tempo->setFixedWidth(93);
    tempo->setButtonSymbols(QAbstractSpinBox::NoButtons);tempo->setAlignment(Qt::AlignCenter);
    tempo->setAccessibleName("Tempo");tempo->setToolTip("Song tempo • Right-click for automation");
    tempo->setKeyboardTracking(false);tempo->setObjectName("tempo");
    transport->addWidget(tempo);
    connect(tempo,&QSpinBox::valueChanged,this,[this](int value){
        if(!song.find(Tempo))edit([&]{song.bpm=value;});
    });
    automationMenu(tempo,Tempo);
    auto right=new QWidget;auto editors=row(right);
    transport->addWidget(right,1);
    gap(editors,2);editors->addStretch();
    audioMeter=new LoadMeter;
    editors->addWidget(audioMeter);gap(editors,3);
    auto meterTimer=new QTimer(audioMeter);
    connect(meterTimer,&QTimer::timeout,audioMeter,[this]{audioMeter->display(sound.audioLoad());});
    meterTimer->start(125);
    auto* viewsBank=new KeyBank("editorBank");
    editors->addWidget(viewsBank);
    browseButton=button(viewsBank->keys,G::Browser,"Browser\tCtrl+B",[this]{toggleBrowser();},40,true);
    browseButton->setObjectName("toggleBrowser");browseButton->setCheckable(true);
    const G icons[]={G::Arrange,G::Piano,G::Automation,G::Mixer};
    for(int i:{int(View::Arrange),int(View::Piano),int(View::Mixer)}){
        auto a=viewMenu->actions().at(i);
        auto b=button(viewsBank->keys,icons[i],a->text()+"\t"+a->shortcut().toString(),[a]{a->trigger();},40,true);
        b->setObjectName("view"+QString::number(i));b->setCheckable(true);
        views[i]=b;
    }
    toolbarAutomation=button(viewsBank->keys,G::Capture,
        "Automation · Move a plug-in control to create a clip. Right-click for parameters.",
        [this]{toolbarAutomationAction(false);},40,true);
    toolbarAutomation->setObjectName("toolbarAutomation");
    toolbarAutomation->setAccessibleName("Create automation clip");
    toolbarAutomation->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(toolbarAutomation,&QWidget::customContextMenuRequested,this,[this]{toolbarAutomationAction(true);});
}
void Window::applyDensity(){
    bool touch=prefs.touch;
    for(auto control:findChildren<QToolButton*>()){
        if(auto b=dynamic_cast<Button*>(control))
            b->setFixedSize(touch?44:b->desktopWidth,touch?44:32);
    }
    transport->parentWidget()->setFixedHeight(touch?56:50);
    tools->parentWidget()->setFixedHeight(touch?52:42);
    time->parentWidget()->setFixedHeight(touch?44:34);
    tempo->setFixedHeight(touch?44:34);
    audioMeter->setFixedHeight(touch?44:34);
    scaleRoot->setFixedHeight(touch?44:32);
    scaleMode->setFixedHeight(touch?44:32);
    gridSnap->setFixedHeight(touch?44:32);
    static_cast<KeyMenuBar*>(menus)->setTouchSize(touch);
    for(auto menu:{fileMenu,editMenu,addMenu,optionsMenu,viewMenu,projectMenu,touchMenu->menu()})
        menu->setStyleSheet(touch?"QMenu::item {padding:13px 26px 13px 12px;}":"");
    browser->applyDensity();
    // Preserve the vertical pitch centre. When all the notes will fit,
    // start the touch view with none of the active clip cropped away.
    int rows=touch?16:25;
    for(int t=0;t<int(song.tracks.size());++t){
        int& base=roll->bases[t];
        base=std::clamp(base+roll->rows/2-rows/2,LowestKey,HighestKey+1-rows);
        if(touch){
            int lo=HighestKey+1,hi=LowestKey-1;
            for(const auto& n:song.tracks[t].clips[slot].notes){
                lo=std::min(lo,n.pitch);hi=std::max(hi,n.pitch);
            }
            if(hi>=lo && hi-lo<rows)base=std::clamp(base,hi-rows+1,lo);
        }
    }
    roll->rows=rows;
    roll->setAttribute(Qt::WA_AcceptTouchEvents,touch);
    arrangeTransport();changeView(mode);
    // Qt normally propagates size requests through nested layouts over
    // several posted events. Invalidate from the key banks outwards now:
    // otherwise a resize in the same frame can leave 44px touch targets
    // overlapping in their old 32px rack until the next event cycle.
    for(auto* rail:{transport,tools}){
        for(auto* widget:rail->parentWidget()->findChildren<QWidget*>())
            if(auto* bank=dynamic_cast<KeyBank*>(widget)){
                bank->setFixedHeight(touch?44:32);
                bank->keys->invalidate();bank->keys->activate();
                bank->updateGeometry();
            }
        for(auto* widget:rail->parentWidget()->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly))
            if(auto* layout=widget->layout()){
                layout->invalidate();layout->activate();
                widget->updateGeometry();
            }
        rail->invalidate();
        rail->activate();
    }
}
void Window::resizeEvent(QResizeEvent*) {arrangeTransport();if(status && status->isVisible())status->place();}
void Window::arrangeTransport(){
    const int menuWidth=menus->sizeHint().width();
    // Give up blank gutters, never target width, the DSP readout, or a
    // transport action. Both 44px key banks stay inside the 820px window.
    const bool tight=width()<900;
    tempo->setFixedWidth(tight?80:93);
    const auto gaps=tight?std::array{3,3,12,4}:std::array{12,10,12,14};
    for(size_t i=0;i<gaps.size();++i)
        railGaps[i]->changeSize(gaps[i],0,QSizePolicy::Fixed,QSizePolicy::Minimum);
    auto* display=time->parentWidget();
    const int margin=tight?4:12;
    display->layout()->setContentsMargins(margin,0,margin,0);
    const int rightWidth=5*browseButton->width()+4+gaps[2]+gaps[3]+audioMeter->width();
    const int fixed=5*browseButton->width()+play->width()+tempo->width()+gaps[0]+gaps[1]+4+
        2*margin+10;
    // Unusually wide fallback fonts must not displace a key at the
    // minimum window size. Measure the longest counter, not the current
    // frame, so the bank never shifts during playback.
    const auto fit=[&](QWidget* field,int preferred,int available,const QString& text){
        QFont face=type(preferred,true,true);
        while(face.pixelSize()>10 && QFontMetrics(face).horizontalAdvance(text)>available)
            face.setPixelSize(face.pixelSize()-1);
        // Some bitmap fallbacks only provide one strike. In that case
        // ask for tighter tracking instead of stealing the next control.
        const int overflow=QFontMetrics(face).horizontalAdvance(text)-available;
        if(overflow>0)
            face.setLetterSpacing(QFont::AbsoluteSpacing,-(overflow+1.)/(text.size()-1));
        if(field->font()!=face)field->setFont(face);
    };
    fit(tempo,14,tempo->width()-16,"200 BPM");
    fit(time,17,width()-fixed-rightWidth-touchMenu->width()-6,"32769.32.16");
    time->setMinimumWidth(time->fontMetrics().horizontalAdvance("32769.32.16")+2);
    const int middleWidth=fixed+time->sizeHint().expandedTo(time->minimumSize()).width();
    // Equal stretch on both flanks centres the transport. Count both at
    // the larger width; otherwise Project can clip while the right fits.
    const int minimum=2*std::max(menuWidth,rightWidth)+middleWidth+24;
    const bool folded=width()<minimum || (prefs.touch && width()<1040);
    touchMenu->setVisible(folded);menus->setVisible(!folded);
    compact=folded || width()<minimum+std::max(elapsed->sizeHint().width(),elapsed->minimumWidth())+16;
    elapsed->setVisible(!compact);
    auto* right=audioMeter->parentWidget();
    right->setMinimumWidth(rightWidth);
    // Keep the first frame clickable when density and size change together.
    for(auto* control:{play,browseButton})
        control->parentWidget()->setFixedHeight(control->height());
    for(auto* cell:{play->parentWidget(),browseButton->parentWidget(),display,menus->parentWidget(),right}){
        cell->layout()->invalidate();cell->layout()->activate();
        cell->updateGeometry();
    }
    transport->invalidate();transport->activate();
}
void Window::toggleBrowser(){
    auto& show=browserOpen[int(mode)];show=!show;
    browser->setVisible(show);browseButton->setChecked(show);
}
bool Window::eventFilter(QObject* object,QEvent* event){
    // A native surface can be shown again without a resize after Qt
    // restores inherited style fonts. Re-measure the two readouts then.
    if(object==this && event->type()==QEvent::Show)arrangeTransport();
    const auto type=event->type();
    if(type!=QEvent::KeyPress && type!=QEvent::FocusIn && type!=QEvent::MouseButtonPress)
        return false;
    auto* target=qobject_cast<QWidget*>(object);
    if(!target || target->window()!=window() || (target!=this && !isAncestorOf(target)))
        return false;
    if(type==QEvent::FocusIn){
        const auto reason=static_cast<QFocusEvent*>(event)->reason();
        tabTraversal=reason==Qt::TabFocusReason || reason==Qt::BacktabFocusReason;
        return false;
    }
    if(type==QEvent::MouseButtonPress){
        tabTraversal=false;
        return false;
    }
    auto* key=static_cast<QKeyEvent*>(event);
    if(key->key()!=Qt::Key_Tab || key->modifiers()!=Qt::NoModifier || tabTraversal ||
       QApplication::activeModalWidget() || QApplication::activePopupWidget())return false;
    if(auto* focus=QApplication::focusWidget();focus && focus!=target)return false;
    if(target!=this && target!=arrange && target!=roll && target!=mixer){
        if(mode!=View::Mixer || !mixer->isAncestorOf(target))return false;
        // A mouse-selected strip, jack or insert is still part of the mixer
        // canvas. Leave forms and keyboard focus traversal (Shift+Tab) alone.
        for(auto* w=target;w && w!=mixer;w=w->parentWidget())
            if(qobject_cast<QLineEdit*>(w) || qobject_cast<QAbstractSpinBox*>(w) ||
               qobject_cast<QComboBox*>(w) || qobject_cast<QTextEdit*>(w) ||
               qobject_cast<QPlainTextEdit*>(w) || qobject_cast<QAbstractItemView*>(w))return false;
    }
    if(!key->isAutoRepeat()){
        const auto& channel=song.tracks[track];
        const auto back=beforeMixer==View::Piano && (!channel.active || channel.isAudio())
            ?View::Arrange:beforeMixer;
        changeView(mode==View::Mixer?back:View::Mixer);
    }
    key->accept();
    return true;
}
void Window::changeView(View v,int at) {
    if(v==View::Mixer && mode!=View::Mixer)beforeMixer=mode;
    if(v==View::Piano && song.tracks[track].isAudio()){
        if(views[int(View::Piano)])views[int(View::Piano)]->setChecked(false);
        if(song.tracks[track].emptyAudio)importAudio(*this,tick(),{},track);
        else editAudioClip(*this,track);
        return;
    }
    if(v==View::Piano && !song.tracks[track].active){
        // A checkable toolbar button has already toggled on press. Opening
        // the picker is not a view switch, including on Cancel / async load.
        if(views[int(View::Piano)])views[int(View::Piano)]->setChecked(false);
        addInstrument();return;
    }
    const bool jumpToClip=v==View::Automation;
    if(jumpToClip)v=View::Arrange;
    if(roll->armed() && v!=View::Piano)stopKeys();
    if(mode==View::Mixer)mixer->cancelGesture();
    if(v==View::Piano && (mode!=View::Piano || at>=0))
        roll->referenceTick=at>=0?at:tick();
    roll->cancel();roll->activeSlide=-1;arrange->cancel();mode=v;
    browser->setVisible(browserOpen[int(v)]);browseButton->setChecked(browserOpen[int(v)]);
    split->setVisible(v==View::Arrange||v==View::Piano);
    const bool paired=v==View::Piano && splitPiano->isChecked();
    // At 820×512 in touch mode reserve a whole track plus its scrollbar.
    roll->setMinimumHeight(paired && prefs.touch?208:240);
    arrange->setMinimumHeight(paired && prefs.touch?166:155);
    arrange->setVisible(v==View::Arrange || paired);
    rollBox->setVisible(v==View::Piano);
    mixer->setVisible(v==View::Mixer);
    for(int i=0;i<4;i++)if(views[i])views[i]->setChecked(v==View(i));
    status->hide();
    sync();if(roll->isVisible())roll->setFocus();else setFocus();
    if(paired){
        arrange->reveal(track);
        const auto pass=roll->passage();
        if(pass.placed() && (pass.first>=arrange->page.end() || pass.end<=arrange->page.first))
            arrange->ensureTime(pass.first);
    }
    if(v==View::Piano && at>=0){
        const auto pass=roll->passage();
        roll->revealTime(at-pass.origin);
        roll->revealNotes(at-pass.origin);
    }
    if(jumpToClip && !song.automation.empty()){
        const auto* a=song.clipById(arrange->selectedId);
        arrange->reveal(track,a?a->id:song.automation.front().id);
    }
    if(roll->armed())keyHint();
}
void Window::newProject() {
    auto fresh=Song::blank(prefs.initialBpm);
    fresh.minimumTicks=0; // previous files keep their explicit historical range
    load(std::move(fresh));
}
bool Window::addInstrument() {
    const int target=freeTrack();
    if(target<0) {
        const auto reason=QString("All %1 instrument tracks are in use.").arg(song.tracks.size());
        status->setText(reason);
        if(!testing)QMessageBox::information(this,"Add instrument track",reason);
        return false;
    }
    picker(false,target);
    return true;
}
void Window::activateTrack(int target,const QString& title){
    if(target<0||target>=int(song.tracks.size()))return;
    auto& channel=song.tracks[target];
    const bool created=!channel.active;
    if(created){
        if(!song.activate(target))return;
        if(roll->armed() && track!=target)stopKeys();
        track=target;slot=0;
        roll->lengths[target]={};roll->referenceTick=-1;roll->fullLength=false;
        roll->fitPitchRange(target,0,true);
        roll->cancel();roll->activeSlide=roll->selected=-1;
    }
    // A source swap must not rename an existing, possibly user-named channel.
    if(!created)return;
    // A project stores a display name only. Never persist the local folder.
    auto name=trackLabel(title.section('/',-1).section('\\',-1));
    if(!name.isEmpty()){
        const auto base=name;
        auto used=[&]{
            for(int t=0;t<int(song.tracks.size());++t)
                if(t!=target && song.tracks[t].active && trackTitle(t)==name)return true;
            return false;
        };
        for(int suffix=2;used();++suffix)name=base+" "+QString::number(suffix);
    }
    channel.name=name.toUtf8().toStdString();
}
QString Window::trackTitle(int target) const {
    return channelName(song,target);
}
void Window::select(int t,int s) {
    arrange->selectedId=0;
    if(track!=t)ay->endPreview(track);
    if(roll->armed() && track!=t)stopKeys();
    if(track!=t || slot!=s){
        roll->fitPitchRange(t,s,false);
        roll->referenceTick=tick();roll->fullLength=false;
    }
    roll->cancel();track=t;slot=s;roll->activeSlide=roll->selected=-1;
    if(mode==View::Piano && song.tracks[t].isAudio())changeView(View::Arrange);
    // Keep an explicit playlist selection and F9's destination in sync.
    // The Master is not a MIDI track; selecting it never reassigns notes.
    if(mode!=View::Mixer && song.tracks[t].active && mixer->selectedBus()!=t)mixer->inspect(t);
    sync();
}
void Window::stop(){ay->stop();if(roll->armed())stopKeys();sound.stop();refresh();}
void Window::togglePlay() {
    if(sound.playing())sound.pause();
    else {
        if(!roll->keys.nativeBinding)ay->endPreview(track);
        if(ay->queuePlay())return;
        const auto region=song.loopRange();
        if(sound.looping()){
            if(tick()<region.first || tick()>=region.end)seek(region.first);
        }else if(tick()>=song.endTick())seek(0);
        if(!sound.start())status->setText("No compatible 48 kHz stereo output. Editing and offline export are available.");
    }
    refresh();
}
void Window::preview(int pitch,int velocity) {
    if(song.tracks[track].isAudio())return;
    if(!prefs.audition || song.rack.instruments[track].midiPort)return;
    if(song.tracks[track].ay.binding){
        if(roll->armed())roll->previewKey(pitch,velocity);
        else ay->preview(track,0,pitch,velocity/127.f);
        return;
    }
    if(song.tracks[track].external.binding) {
        if(roll->armed())roll->previewKey(pitch,velocity);
        else status->setText(keyAction->isEnabled()?"Enable the typing keyboard (Ctrl+K) to audition this VST3.":"Relink a local VST3 instrument before previewing.");
        return;
    }
    if(!sound.audition(song,track,pitch,velocity))
        status->setText("No compatible 48 kHz stereo output for preview.");
}
void Window::refresh() {
    int t=tick(),ms=sound.position()/48;
    auto z=[](int n,int size=2){return QString::number(n).rightJustified(size,'0');};
    auto pos=song.meter.position(t);
    time->setText(z(pos.bar)+"."+z(pos.beat)+"."+z(pos.part/Step+1));
    elapsed->setText(z(ms/60000)+":"+z(ms/1000%60)+"."+z(ms%1000,3));
    play->symbol=sound.playing()?G::Pause:G::Play;
    play->setChecked(sound.playing());
    if(song.find(Tempo)){
        QSignalBlocker b(tempo);
        tempo->setValue(song.value(Tempo,t));
    }
    if(sound.getPeak()>0)meterTail=60;
    if(arrange->isVisible()){arrange->follow(t);arrange->update();}
    if(roll->isVisible()){roll->followTime();roll->update();}
    if(mixer->isVisible())mixer->sync();
    else if(!effectEditors.isEmpty())feedEffects(sound.meters());
}
void Window::sync(){
    ay->syncCaptureSource();
    syncProjectBackup();
    syncKeys();
    browser->catalog->sync();
    browser->project->sync();
    syncMissingAssets(*this);
    arrange->sync();
    syncKinu();syncEffects();
    setWindowTitle((file.isEmpty()?QString("Untitled"):QFileInfo(file).fileName())+
                   (saved==song?"":" *")+(mode==View::Piano?"  ·  "+trackTitle(track):QString())+"  ·  Ayaori");
    autoCrossfadeAction->setChecked(song.autoCrossfade);
    undoAction->setEnabled(history.canUndo());
    redoAction->setEnabled(history.canRedo());
    QSignalBlocker b(tempo);
    tempo->setReadOnly(song.find(Tempo)!=nullptr);
    if(auto* field=tempo->findChild<QLineEdit*>())
        field->setCursor(tempo->isReadOnly()?Qt::ArrowCursor:Qt::IBeamCursor);
    tempo->setValue(song.value(Tempo,tick()));
    const QString tempoStyle=song.find(Tempo)?"color:palette(highlight)":"";
    if(tempo->styleSheet()!=tempoStyle){
        tempo->setStyleSheet(tempoStyle);
        arrangeTransport();
    }
    roll->syncTimeline();
    roll->syncView();
    syncRollTools();
#ifdef AYAORI_HAS_NOTE_SLIDES
    bool supported=roll->canGlide();
    slide->setVisible(true);
    slide->setEnabled(supported);
    const auto caps=slideCapabilities(song,track);
    slide->setToolTip(!supported ? "Slide note · Unavailable: this instrument has no per-note glide." :
        !caps.volume && caps.pitch ?
        "Slide note · Pitch only on this instrument · S\nAlt-drag to attach to one held note." :
        "Slide note · Pitch, level, pan and fine pitch · S\nAlt-drag to attach to one held note.");
    if(!supported && roll->tool==Roll::Glide)roll->tool=Roll::Draw;
    slide->setChecked(roll->tool==Roll::Glide);
#endif
    selectTool->setChecked(roll->tool==Roll::Select);
    pencil->setChecked(roll->tool==Roll::Draw);rubber->setChecked(roll->tool==Roll::Erase);
    auto& notes=clip().notes;
    auto it=std::find_if(notes.begin(),notes.end(),[this](const auto& n){return n.id==roll->selected;});
    if(it==notes.end())roll->activeSlide=roll->selected=-1;
#ifdef AYAORI_HAS_NOTE_SLIDES
    else if(roll->activeSlide>=int(it->slides.size()))roll->activeSlide=-1;
#endif
    roll->readySelection();
    refresh();
}
void Window::publish(bool keepTime){
    if(!song.tracks[track].active) {
        track=0;
        for(int t=0;t<int(song.tracks.size());++t)if(song.tracks[t].active){track=t;break;}
        if(!song.tracks[track].active && mode==View::Piano)changeView(View::Arrange);
    }
    if(mode==View::Piano && song.tracks[track].isAudio())changeView(View::Arrange);
    ay->refresh();
    rebuildLive(keepTime);
    refreshVst();
    refreshVstFx();
}
void Window::rebuildLive(bool keepTime){
    int t=keepTime?tick():0;
    auto plan=compileLive(song);
    bool retimed=clock.bpm!=plan.clock.bpm||clock.boundaries!=plan.clock.boundaries;
    // Keep an edit cursor in future empty space without extending the song.
    if(t>plan.clock.endTick && !sound.playing())clock=timeline(song,Rate,t);
    else clock=plan.clock;
    sound.publish(std::move(plan),song.meter);
    if(!keepTime || retimed || t>clock.endTick)sound.seek(clock.frame(t));
    sync();
}
bool Window::commit(const Song& before) {
    bool changed=before!=song;
    if(changed)if(const auto* error=noteGroupError(song)){
        song=before;sync();
        this->error(QString::fromUtf8(error));
        return false;
    }
    if(changed && !song.withinRenderBudget()){
        song=before;
        status->setText("Arrangement too dense. Shorten a repeat or simplify layered instruments or slides.");
        sync();return false;
    }
    if(!history.commit(before)){
        if(changed)status->setText("Edit cancelled: clip or polyphony limit reached.");
        sync();return false;
    }
    // Audio indices shift when regions are detached or reordered. Never
    // let a subsequent Delete address the old index in a different lane.
    std::erase_if(arrange->clips,[&](const auto& c){
        if(!c.audio)return false;
        const auto& from=before.tracks[c.track];
        const auto& to=song.tracks[c.track];
        return from.audioCount()!=to.audioCount() || c.index>=from.audioCount() ||
               from.audioAt(c.index).data!=to.audioAt(c.index).data;
    });
    publish();
    if(track>=0 && !before.tracks[track].active && song.tracks[track].active)
        arrange->reveal(track);
    return true;
}
void Window::edit(const std::function<void()>& operation){
    Song before=song;operation();commit(before);
}
void Window::undo(bool redo){
    if(cancelEffectGesture() || mixer->cancelGesture())return;
    roll->cancel();roll->activeSlide=-1;arrange->cancel();
    const auto current=song.storage;
    if(redo?history.redo():history.undo()){
        arrange->clips.clear();
        // An undo from before Save As must not restore the old directory
        // identity, or turn the open project back into an unsaved one.
        if(song.storage.id!=current.id)song.storage=current;
        sound.loop(song.loopEnabled());loop->setChecked(sound.looping());
        publish();
    }
}
void Window::duplicate(){
    const auto& channel=song.tracks[track];
    const int next=1-slot;
    if(clip().notes.empty() || !channel.clips[next].notes.empty())return;
    const auto source=channel.placements[slot];
    const int first=channel.end(slot);
    const int length=std::min(source.source,source.length);
    if(first>MaxSongTicks-length){
        status->setText("Not enough space after this pattern. Move it earlier before duplicating.");
        return;
    }
    auto before=song;
    song.duplicate(track,slot);
    song.tracks[track].placements[next]={source.source,length,first==next*ClipTicks?-1:first};
    if(commit(before)){
        select(track,next);
        arrange->ensureTime(first);
    }
}
void Window::mute(int t) {
    Target target{Param::Mute,t+1};
    if(song.find(target)){automation(target);return;}
    edit([&]{auto& m=song.tracks[t].mute;m=!m;});
}
void Window::error(const QString& s){
    status->setText(s);
    if(!testing)QMessageBox::warning(this,"Project",s);
}
bool Window::save(bool choose) {
    if(choose || file.isEmpty())return project::chooseFolder(*this);
    return saveAs(file);
}
bool Window::discard(){
    if(saved==song || testing)return true;
    auto result=QMessageBox::question(this,"Unsaved project","Save changes before continuing?",
                    QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
    return result==QMessageBox::Discard || (result==QMessageBox::Save && save());
}
void Window::load(Song content,QString path){
    browser->project->reset();
    sound.stopPreview();
    if(roll->armed())stopKeys();
    arrange->cancel();
    for(auto& ticket:libraryTicket)++ticket;
    syncKinu(true);syncEffects(true);ay->reset();
    mixer->cancelGesture();
    roll->cancel();sound.stop();history=History{};saved=song=std::move(content);file=path;
    loadProjectStorage();
    recheckLocalVstFiles(*this);
    mixer->reset();
    roll->activeSlide=roll->selected=-1;
    track=0;slot=0;
    roll->selectionIds.clear();roll->lengths={};roll->referenceTick=-1;roll->fullLength=false;roll->pageClip=-1;
    for(int t=0;t<int(song.tracks.size());++t)roll->fitPitchRange(t,0,true);
    // Opening the last used slot implicitly would jump long sessions to
    // the bottom. Start at the first occupied channel, skipping holes.
    for(int t=0;t<int(song.tracks.size());++t)
        if(song.tracks[t].active){track=t;break;}
    sound.loop(song.loopEnabled());loop->setChecked(sound.looping());
    arrange->selectedId=0;arrange->clips.clear();arrange->scroll->setValue(0);
    arrange->page.reset();arrange->lastPlaying=-1;arrange->scrollResidual=0;
    publish(false);
    changeView(View::Arrange);
    if(song.tracks[track].active)arrange->reveal(track);
    // Keep an intentional silent intro, but don't open a late-only
    // session on an apparently empty eight-bar page. Playback stays at 0.
    int first=MaxSongTicks;
    for(const auto& tr:song.tracks)if(tr.active)
        for(int s:{0,1})if(!tr.clips[s].notes.empty() && tr.visibleStart(s)<tr.end(s))
            first=std::min(first,tr.visibleStart(s));
    for(const auto& a:song.automation)first=std::min(first,a.first);
    if(first>=arrange->page.end() && first<MaxSongTicks)arrange->ensureTime(first);
    showInfoCard();
    if(!file.isEmpty())syncMissingAssets(*this,true);
}
void Window::openFile(QString path){
    if(path.isEmpty())path=QFileDialog::getOpenFileName(this,"Open project",file,"Ayaori projects (*.ayaori)");
    if(path.isEmpty()||!discard())return;
    try{load(readSong(pathOf(path)),path);}
    catch(const std::exception& e){error(QString::fromUtf8(e.what()));}
}
void Window::closeEvent(QCloseEvent* e){if(discard())e->accept();else e->ignore();}
}
