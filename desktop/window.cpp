// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "library.hpp"
#include "catalog_view.hpp"
#include "browser.hpp"
#include <QApplication>
#include <QCloseEvent>
#include <QFileDialog>
#include <QKeyEvent>
#include <QInputDialog>
#include <QMessageBox>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardPaths>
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
namespace {
struct Peak final:Pane {
    using Pane::Pane;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);int x=26;
        glyph(p,G::Sound,QRectF(1,height()/2-9,18,18),dim);
        auto r=QRect(x,height()/2-7,width()-x-2,14);
        p.fillRect(r,seam);
        int n=(r.width()-4)/5;
        auto db=w.level?20*std::log10(w.level*.0001):-60.;
        int count=int(n*std::clamp((db+54.)/54.,0.,1.));
        for(int i=0;i<n;++i)for(int y:{-4,1})
            p.fillRect(x+2+i*5,height()/2+y,4,3,i<count?(i>=n-1?red:i>=n-4?amber:sea):grid);
    }
};
}
Window::Window(bool test,QString settingsFile,QString folder):testing(test),settingsPath(settingsFile),sound(test) {
    if(!testing && settingsPath.isEmpty())
        settingsPath=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)+"/preferences.json";
    setMinimumSize(820,520);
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
    library=new Library(this);
    browser=new Browser(*this,folder);
    body->addWidget(browser);body->addWidget(workspace);
    body->setStretchFactor(0,0);body->setStretchFactor(1,1);
    body->setSizes({235,1200});
    auto stack=column(workspace);
    split=new QSplitter(Qt::Vertical);split->setHandleWidth(5);split->setChildrenCollapsible(false);
    stack->addWidget(split,1);
    arrange=new Arrangement(*this);arrange->setObjectName("arrangement");arrange->setMinimumHeight(155);
    arrange->setAcceptDrops(true);arrange->setMouseTracking(true);
    arrange->setAccessibleName("Arrangement: select a clip, double-click for piano roll");
    split->addWidget(arrange);
    rollBox=new QWidget;auto bottom=column(rollBox);buildTools(bottom);
    roll=new Roll(*this);roll->setObjectName("roll");roll->setMinimumHeight(240);
    roll->setAccessibleName("Piano roll");roll->setMouseTracking(true);roll->setFocusPolicy(Qt::StrongFocus);
    bottom->addWidget(roll,1);
    split->addWidget(rollBox);
    split->setSizes({226,620});
    lanes=new Lanes(*this);lanes->setMouseTracking(true);lanes->setObjectName("automation");lanes->setAccessibleName("Automation clips");
    stack->addWidget(lanes,1);
    mixer=new Mixer(*this);mixer->setObjectName("mixer");
    stack->addWidget(mixer,1);
    status=label(top,"",dim,11);
    status->setTextFormat(Qt::PlainText);
    status->setFixedHeight(21);status->setIndent(11);
    status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    status->setStyleSheet("background:#191c20");
    connect(&pulse,&QTimer::timeout,this,[this]{
        sound.collect();
        if(roll->armed() && roll->keys.state!=sound.liveKeys.state())syncKeys();
        if(sound.playing()||play->isChecked()||level)refresh();
        else if((level=sound.getPeak())>0)peakDisplay->update();
    });
    pulse.start(33);
    load(demo());
    applyPreferences(readPreferences(settingsPath));
    changeView(View::Arrange);
}
Window::~Window(){
    // QWidget would hide the children after this object's sound member was
    // destroyed. Browser and mixer hide handlers must run while it is alive.
    pulse.stop();syncKinu(true);
    hide();sound.stop();
    delete body;
}
void Window::buildMenus() {
    menus=new QMenuBar;menus->setNativeMenuBar(false);
    transport->addWidget(menus);menus->setSizePolicy(QSizePolicy::Maximum,QSizePolicy::Preferred);
    fileMenu=menus->addMenu("&File");
    fileMenu->addAction("&New project",QKeySequence::New,this,[this]{if(discard()){Song fresh;fresh.bpm=prefs.initialBpm;load(std::move(fresh));}});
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
    editMenu->addAction("Copy note",QKeySequence::Copy,this,[this]{if(roll->isVisible())roll->copySelected(false);});
    editMenu->addAction("Cut note",QKeySequence::Cut,this,[this]{if(roll->isVisible())roll->copySelected(true);});
    editMenu->addAction("Paste note at playhead",QKeySequence::Paste,this,[this]{if(roll->isVisible())roll->paste();});
    duplicateAction=editMenu->addAction("Duplicate clip into other slot",QKeySequence("Ctrl+D"),this,[this]{duplicate();});
    editMenu->addAction("Delete selected note",QKeySequence::Delete,this,[this]{
        if(roll->isVisible())roll->removeSelected();
    });
    editMenu->addSeparator();
    editMenu->addAction("Preferences…",QKeySequence("Ctrl+,"),this,[this]{settings();});
    viewMenu=menus->addMenu("&View");
    QString names[]={"Arrangement","Piano roll","Automation","Mixer"};
    for(int i=0;i<4;i++)viewMenu->addAction(names[i],QKeySequence(Qt::Key_F6+i),this,[this,i]{
        changeView(mode==View(i)?View::Arrange:View(i));
    });
    viewMenu->addSeparator();
    viewMenu->addAction("File browser",QKeySequence("Ctrl+B"),this,[this]{toggleBrowser();});
    projectMenu=menus->addMenu("&Project");
    projectMenu->addAction("Attach / relink VST3 instrument…",this,[this]{chooseVst();});
    projectMenu->addAction("VST3 parameters…",this,[this]{editVst();});
    keyAction=projectMenu->addAction("Play VST3 on typing keyboard",QKeySequence("Ctrl+K"),this,[this]{toggleKeys();});
    keyAction->setCheckable(true);
    keyAction->setAutoRepeat(false);
    keyAction->setObjectName("liveVstKeys");
    projectMenu->addAction("Attach / relink VST3 effect…",this,[this]{chooseVstFx();});
    projectMenu->addAction("VST3 effect Mix…",this,[this]{
        if(!song.tracks[track].externalFx.source.binding)return;
        bool ok=false;const int n=QInputDialog::getInt(this,"VST3 effect","Mix (%)",song.tracks[track].externalFx.mix,0,100,1,&ok);
        if(ok)edit([&]{song.tracks[track].externalFx.mix=n;});
    });
    projectMenu->addAction("Toggle VST3 effect bypass",this,[this]{
        if(song.tracks[track].externalFx.source.binding)edit([&]{auto& fx=song.tracks[track].externalFx;fx.bypass=!fx.bypass;});
    });
    projectMenu->addAction("Detach VST3 effect",this,[this]{
        if(song.tracks[track].externalFx.source.binding)edit([&]{song.tracks[track].externalFx={};});
    });
    projectMenu->addAction("Detach VST3 instrument",this,[this]{
        if(song.tracks[track].external.binding)edit([this]{song.tracks[track].external={};});
    });
    projectMenu->addAction("Project settings…",QKeySequence("Alt+Return"),this,[this]{signature(0);});
    projectMenu->addAction("Time signature at playhead…",this,[this]{signature(tick());});
    projectMenu->addSeparator();
    projectMenu->addAction("Tempo automation…",this,[this]{automation(Tempo);});
    projectMenu->addAction("Gain automation…",this,[this]{automation({Param::Gain,track+1});});
    projectMenu->addAction("Mute automation…",this,[this]{automation({Param::Mute,track+1});});
    projectMenu->addSeparator();
    auto rootKey=projectMenu->addAction("Sample root note…",this,[this]{
        auto& sample=song.tracks[track].sample;
        if(!sample.data)return;
        QStringList notes;
        for(int i=24;i<=95;++i)notes.append(noteName(i));
        bool ok=false;
        auto name=QInputDialog::getItem(this,"Sample root",trackName[track]+" plays unpitched at:",
                                        notes,sample.rootKey-24,false,&ok);
        if(ok)edit([&]{sample.rootKey=24+int(notes.indexOf(name));});
    });
    auto reset=projectMenu->addAction("Restore built-in instrument",this,[this]{
        edit([&]{song.tracks[track].sample={};});
    });
    connect(projectMenu,&QMenu::aboutToShow,this,[this,rootKey,reset]{
        const auto& slot=song.tracks[track].sample;
        rootKey->setEnabled(bool(slot.data));reset->setEnabled(bool(slot.data));
        rootKey->setText(slot.data?trackName[track]+" sample root: "+noteName(slot.rootKey)+"…":"Sample root note…");
        reset->setText("Restore "+trackName[track]+" instrument");
    });
    for(auto key:{Qt::Key_Space,Qt::Key_Home,Qt::Key_Escape}){
        auto s=new QShortcut(QKeySequence(key),this);
        connect(s,&QShortcut::activated,this,[this,key]{
            if(key==Qt::Key_Escape){if(roll->armed()){stopKeys();return;}if(mixer->cancelGesture())return;if(roll->drag)roll->cancel();else changeView(View::Arrange);}
            if(key==Qt::Key_Home)seek(0);
            if(key==Qt::Key_Space)togglePlay();
        });
    }
}
void Window::buildTransport(QBoxLayout* box){
    transport=row(bar(box,50),5);
    buildMenus();
    touchMenu=button(transport,G::More,"Main menu",[]{});
    auto popup=new QMenu(touchMenu);
    for(auto menu:{fileMenu,editMenu,viewMenu,projectMenu})popup->addMenu(menu);
    touchMenu->setPopupMode(QToolButton::InstantPopup);touchMenu->setMenu(popup);
    touchMenu->hide();
    gap(transport,6);
    undoButton=button(transport,G::Undo,"Undo\tCtrl+Z",[this]{undo();},31);
    redoButton=button(transport,G::Redo,"Redo\tCtrl+Y",[this]{undo(true);},31);
    gap(transport);
    auto home=button(transport,G::Home,"Go to start\tHome",[this]{seek(0);},39,true);
    auto halt=button(transport,G::Stop,"Stop and return to start",[this]{stop();},39,true);
    play=button(transport,G::Play,"Play / pause\tSpace",[this]{togglePlay();},42,true);
    play->setCheckable(true);play->setObjectName("play");
    loop=button(transport,G::Loop,"Loop song",[this]{sound.loop(loop->isChecked());},39,true);
    loop->setCheckable(true);loop->setChecked(true);halt->setObjectName("stop");home->setObjectName("start");
    transport->addSpacing(12);
    auto display=new QWidget;display->setObjectName("timeDisplay");
    display->setStyleSheet("#timeDisplay{background:#191c20; border-radius:4px; border:1px solid #111419;}");
    display->setFixedHeight(34);auto d=row(display,0,12);d->setContentsMargins(12,0,12,0);
    time=label(d,"00.00.00",ink,17,true,true);time->setMinimumWidth(90);
    elapsed=label(d,"00:00.000",dim,13,false,true);elapsed->setMinimumWidth(72);
    transport->addWidget(display);
    transport->addSpacing(10);
    tempo=new QSpinBox;tempo->setRange(60,200);tempo->setSuffix(" BPM");
    tempo->setFont(type(14,true,true));tempo->setFixedWidth(93);
    tempo->setButtonSymbols(QAbstractSpinBox::NoButtons);tempo->setAlignment(Qt::AlignCenter);
    tempo->setAccessibleName("Tempo");tempo->setToolTip("Song tempo • Right-click for automation");
    tempo->setKeyboardTracking(false);tempo->setObjectName("tempo");
    transport->addWidget(tempo);
    connect(tempo,&QSpinBox::valueChanged,this,[this](int value){
        if(!song.find(Tempo))edit([&]{song.bpm=value;});
    });
    automationMenu(tempo,Tempo);
    transport->addStretch(1);
    gap(transport,6);
    browseButton=button(transport,G::Browser,"File browser\tCtrl+B",[this]{toggleBrowser();},39);
    browseButton->setObjectName("toggleBrowser");browseButton->setCheckable(true);
    const G icons[]={G::Arrange,G::Piano,G::Automation,G::Mixer};
    for(int i=0;i<4;i++){
        auto a=viewMenu->actions().at(i);
        auto b=button(transport,icons[i],a->text()+"\t"+a->shortcut().toString(),[a]{a->trigger();},39);
        b->setObjectName("view"+QString::number(i));b->setCheckable(true);
        views[i]=b;
    }
    transport->addStretch(1);
    peakDisplay=new Peak(*this);peakDisplay->setMinimumWidth(84);peakDisplay->setMaximumWidth(228);
    peakDisplay->setToolTip("Output peak • last audio block group");transport->addWidget(peakDisplay,2);
}
void Window::buildTools(QBoxLayout* box){
    tools=row(bar(box,42),4);tools->addSpacing(5);
    clips=new QComboBox;clips->setAccessibleName("Edit clip");clips->setObjectName("clips");
    for(int t=0;t<3;++t)for(int s=0;s<2;++s)clips->addItem(clipName(t,s));
    clips->setFixedWidth(113);tools->addWidget(clips);
    connect(clips,&QComboBox::activated,this,[this](int i){select(i/2,i%2);});
    gap(tools);
    copy=button(tools,G::Copy,"Duplicate clip\tCtrl+D",[this]{duplicate();});
    gap(tools);
    selectTool=button(tools,G::Select,"Select / move notes\tV",[this]{roll->changeTool(Roll::Select);});
    pencil=button(tools,G::Draw,"Draw notes\tB",[this]{roll->changeTool(Roll::Draw);});
    rubber=button(tools,G::Erase,"Erase notes\tE",[this]{roll->changeTool(Roll::Erase);});
    for(auto button:{selectTool,pencil,rubber})button->setCheckable(true);
#ifdef AYAORI_HAS_NOTE_SLIDES
    slide=button(tools,G::Glide,"Slide the selected note to a target pitch\tS",[this]{roll->changeTool(Roll::Glide);});
    slide->setCheckable(true);slide->setObjectName("slide");
#endif
    gap(tools);
    auto snap=gridSnap=new QComboBox;snap->setAccessibleName("Snap interval");
    snap->setToolTip("Snap new notes to grid");snap->addItems({"1/16","1/8","1/4","1/2"});
    tools->addWidget(snap);
    connect(snap,&QComboBox::activated,this,[this](int i){roll->step=1<<i;roll->update();});
    ghost=button(tools,G::Ghost,"Ghost notes from other tracks",[this]{roll->ghost=ghost->isChecked();roll->update();});
    ghost->setCheckable(true);ghost->setChecked(true);
    keyButton=button(tools,G::Keyboard,"Play VST3 on typing keyboard\tCtrl+K",[this]{toggleKeys();});
    keyButton->setObjectName("liveVstKeyboard");
    keyButton->setCheckable(true);
    tools->addStretch(1);values=label(tools,"",dim,12,false,true);
    values->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    tools->setStretch(tools->indexOf(values),4);values->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    gap(tools);
    expand=button(tools,G::Maximize,"Expand / collapse piano roll\tF7",[this]{
        changeView(mode==View::Piano?View::Arrange:View::Piano);
    });
    expand->setObjectName("expand");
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
    tempo->setMinimumHeight(touch?44:0);
    clips->setMinimumHeight(touch?44:0);
    gridSnap->setMinimumHeight(touch?44:0);
    menus->setStyleSheet(touch?"QMenuBar::item {padding: 12px 9px;}":"");
    for(auto menu:{fileMenu,editMenu,viewMenu,projectMenu,touchMenu->menu()})
        menu->setStyleSheet(touch?"QMenu::item {padding:13px 26px 13px 12px;}":"");
    browser->applyDensity();
    // Preserve the vertical pitch centre. When all the notes will fit,
    // start the touch view with none of the active clip cropped away.
    int rows=touch?16:25;
    for(int t=0;t<3;++t){
        int& base=roll->bases[t];
        base=std::clamp(base+roll->rows/2-rows/2,24,96-rows);
        if(touch){
            int lo=96,hi=23;
            for(const auto& n:song.tracks[t].clips[slot].notes){
                lo=std::min(lo,n.pitch);hi=std::max(hi,n.pitch);
            }
            if(hi>=lo && hi-lo<rows)base=std::clamp(base,hi-rows+1,lo);
        }
    }
    roll->rows=rows;
    roll->setAttribute(Qt::WA_AcceptTouchEvents,touch);
    arrangeTransport();changeView(mode);
}
void Window::resizeEvent(QResizeEvent*) {arrangeTransport();}
void Window::arrangeTransport(){
    bool folded=prefs.touch&&width()<1040;
    touchMenu->setVisible(folded);menus->setVisible(!folded);
    compact=width()<(prefs.touch?1210:1090);
    elapsed->setVisible(!compact);
    peakDisplay->setVisible(!compact);
    undoButton->setVisible(width()>=(prefs.touch?900:960));
    redoButton->setVisible(width()>=(prefs.touch?900:960));
}
void Window::toggleBrowser(){
    auto& show=browserOpen[int(mode)];show=!show;
    browser->setVisible(show);browseButton->setChecked(show);
}
void Window::changeView(View v) {
    if(roll->armed() && (v==View::Automation || v==View::Mixer || (v==View::Arrange && prefs.touch)))stopKeys();
    if(mode==View::Mixer)mixer->cancelGesture();
    roll->cancel();roll->activeSlide=-1;lanes->draft.reset();arrange->resizeTrack=-1;mode=v;
    browser->setVisible(browserOpen[int(v)]);browseButton->setChecked(browserOpen[int(v)]);
    split->setVisible(v==View::Arrange||v==View::Piano);
    arrange->setVisible(v==View::Arrange);
    rollBox->setVisible(v==View::Piano || (v==View::Arrange&&!prefs.touch));
    lanes->setVisible(v==View::Automation);
    mixer->setVisible(v==View::Mixer);
    for(int i=0;i<4;i++)views[i]->setChecked(v==View(i));
    expand->symbol=v==View::Piano?G::Collapse:G::Maximize;expand->update();
    const QString hints[]={
        "Drag clip edge    Loop        •        Double-click    Piano roll        •        Right-click ruler    Time signature",
        "Right-click ruler    Set loop end        •        B / V / E    Tools        •        Ctrl-drag    Copy        •        Drag note edge    Resize",
        "Click + to create an automation clip        •        Double-click a clip to edit points",
        "Click channel name    Inspect        •        Add FX    Insert effect        •        Drag slots    Reorder        •        Right-click gain or mute    Automation"
    };
    if(prefs.touch && v==View::Arrange)status->setText("Drag the right edge to loop     •     Double-tap a clip for the piano roll     •     Project menu for signature markers");
    else if(prefs.touch && v==View::Piano)status->setText("Swipe keys to scroll     •     Pinch to zoom pitch     •     Drag the ruler corner to set the loop end");
    else status->setText(hints[int(v)]);
    sync();if(roll->isVisible())roll->setFocus();else setFocus();
    if(roll->armed())keyHint();
}
void Window::select(int t,int s) {
    roll->cancel();track=t;slot=s;roll->activeSlide=roll->selected=-1;sync();
}
void Window::stop(){if(roll->armed())stopKeys();sound.stop();level=0;refresh();}
void Window::togglePlay() {
    if(sound.playing())sound.pause();
    else {
        if(tick()>=SongTicks)seek(0);
        if(!sound.start())status->setText("No compatible 48 kHz stereo output. Editing and offline export are available.");
    }
    refresh();
}
void Window::preview(int pitch,int velocity) {
    if(!prefs.audition)return;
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
    if(auto a=song.find(Tempo)){
        QSignalBlocker b(tempo);
        tempo->setValue(int(std::lround(a->at(t))));
    }
    const auto old=level;
    level=std::max(sound.getPeak(),int(level*.9));
    if(old!=level)peakDisplay->update();
    if(arrange->isVisible())arrange->update();
    if(roll->isVisible())roll->update();
    if(lanes->isVisible())lanes->update();
    if(mixer->isVisible())mixer->sync();
}
void Window::sync(){
    syncKeys();
    browser->catalog->sync();
    lanes->sync();
    syncKinu();
    setWindowTitle((file.isEmpty()?QString("Untitled"):QFileInfo(file).fileName())+
                   (saved==song?"":" *")+"  ·  Ayaori");
    undoAction->setEnabled(history.canUndo());undoButton->setEnabled(history.canUndo());
    redoAction->setEnabled(history.canRedo());redoButton->setEnabled(history.canRedo());
    QSignalBlocker b(tempo);
    tempo->setReadOnly(song.find(Tempo)!=nullptr);
    tempo->setValue(song.value(Tempo,tick()));
    tempo->setStyleSheet(song.find(Tempo)?"color:#ffb85a":"");
    clips->setCurrentIndex(track*2+slot);
#ifdef AYAORI_HAS_NOTE_SLIDES
    bool supported=roll->canGlide();
    slide->setVisible(supported);
    if(!supported && roll->tool==Roll::Glide)roll->tool=Roll::Draw;
    slide->setChecked(roll->tool==Roll::Glide);
#endif
    selectTool->setChecked(roll->tool==Roll::Select);
    pencil->setChecked(roll->tool==Roll::Draw);rubber->setChecked(roll->tool==Roll::Erase);
    copy->setEnabled(!clip().notes.empty());duplicateAction->setEnabled(copy->isEnabled());
    copy->setToolTip("Replace "+clipName(track,1-slot)+" with a copy of "+clipName(track,slot)+" (Ctrl+D)");
    auto& notes=clip().notes;
    auto it=std::find_if(notes.begin(),notes.end(),[this](const auto& n){return n.id==roll->selected;});
    if(it==notes.end())roll->activeSlide=roll->selected=-1;
    values->setText((it!=notes.end()?noteName(it->pitch)+"    ":QString())+
        QString("Length  %1/16     Velocity  %2").arg(it!=notes.end()?it->length/Step:roll->length).arg(it!=notes.end()?it->velocity:roll->velocity));
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(it!=notes.end())roll->updateSlideReadout(*it);
#endif
    refresh();
}
void Window::publish(bool keepTime){
    rebuildLive(keepTime);
    refreshVst();
    refreshVstFx();
}
void Window::rebuildLive(bool keepTime){
    int t=keepTime?tick():0;
    auto plan=compileLive(song);
    bool retimed=clock.bpm!=plan.clock.bpm||clock.boundaries!=plan.clock.boundaries;
    clock=plan.clock;
    sound.publish(std::move(plan));
    if(!keepTime || retimed)sound.seek(clock.frame(t));
    sync();
}
bool Window::commit(const Song& before) {
    bool changed=before!=song;
    if(!history.commit(before)){
        if(changed)status->setText("Edit cancelled: clip or polyphony limit reached.");
        sync();return false;
    }
    publish();return true;
}
void Window::edit(const std::function<void()>& operation){
    Song before=song;operation();commit(before);
}
void Window::undo(bool redo){
    if(mixer->cancelGesture())return;
    roll->cancel();roll->activeSlide=-1;lanes->draft.reset();arrange->resizeTrack=-1;if(redo?history.redo():history.undo())publish();
}
void Window::duplicate(){
    if(clip().notes.empty())return;
    auto before=song;
    song.duplicate(track,slot);
    if(commit(before))select(track,1-slot);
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
    QString out=file;
    if(choose||out.isEmpty()){
        out=QFileDialog::getSaveFileName(this,"Save project",file,"Ayaori projects (*.ayaori)");
        if(out.isEmpty())return false;
        if(!out.endsWith(".ayaori",Qt::CaseInsensitive))out+=".ayaori";
    }
    return saveAs(out);
}
bool Window::saveAs(const QString& path) {
    try{saveSong(song,pathOf(path));}
    catch(const std::exception& e){error(QString::fromUtf8(e.what()));return false;}
    file=path;saved=song;sync();status->setText("Saved "+QFileInfo(file).fileName());return true;
}
bool Window::discard(){
    if(saved==song || testing)return true;
    auto result=QMessageBox::question(this,"Unsaved project","Save changes before continuing?",
                    QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
    return result==QMessageBox::Discard || (result==QMessageBox::Save && save());
}
void Window::load(Song content,QString path){
    if(roll->armed())stopKeys();
    for(auto& ticket:libraryTicket)++ticket;
    syncKinu(true);
    mixer->cancelGesture();
    roll->cancel();sound.stop();history=History{};saved=song=std::move(content);file=path;
    mixer->reset();
    roll->activeSlide=roll->selected=-1;track=2;slot=0;publish(false);
}
void Window::openFile(QString path){
    if(path.isEmpty())path=QFileDialog::getOpenFileName(this,"Open project",file,"Ayaori projects (*.ayaori)");
    if(path.isEmpty()||!discard())return;
    try{load(readSong(pathOf(path)),path);changeView(View::Arrange);}
    catch(const std::exception& e){error(QString::fromUtf8(e.what()));}
}
void Window::closeEvent(QCloseEvent* e){if(discard())e->accept();else e->ignore();}
}
