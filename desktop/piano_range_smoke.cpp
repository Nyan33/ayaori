// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "legacy_fixture.hpp"
#include "smoke_input.hpp"
#include "export.hpp"
#include "project.hpp"
#include <QDir>
#include <QInputDialog>
#include <QFocusEvent>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
constexpr int measure=4*PPQ;
constexpr int atBar(int b){return (b-1)*measure;}

bool jump(Window& w,int number){
    bool seen=false;
    w.activateWindow();w.roll->setFocus();workflow::pump();
    QTimer::singleShot(0,&w,[&]{
        auto* panel=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if(!panel)return;
        panel->setIntValue(number);seen=panel->intValue()==number;panel->accept();
    });
    key(*w.roll,Qt::Key_G,Qt::ControlModifier);
    w.activateWindow();w.roll->setFocus();workflow::pump();
    return seen && w.mode==View::Piano && w.roll->isVisible();
}
void wheel(Roll& roll,int x,int y,Qt::KeyboardModifier mods=Qt::NoModifier){
    const auto p=roll.gridRect().center();
    QWheelEvent ev(p,roll.mapToGlobal(p),{},QPoint(x,y),Qt::NoButton,mods,Qt::NoScrollPhase,false);
    QApplication::sendEvent(&roll,&ev);
}
bool cue(Window& w){
    std::array<float,1024> audio{};
    w.sound.pull(audio.data(),512);w.sound.collect();
    return !w.sound.playing() && std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.001f;});
}

// Use real Qt button/down-state combinations: button() == NoButton during
// Move, even when the middle button is the only one held.
void middle(QWidget& target,QPoint pos,QEvent::Type type,Qt::KeyboardModifiers mods={}){
    const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::MiddleButton;
    const auto held=type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::MiddleButton;
    QMouseEvent event(type,pos,target.mapToGlobal(pos),button,held,mods);
    QApplication::sendEvent(&target,&event);
}
int tryHand(Window& w,TimelinePane& owner,QPoint start,QPoint delta,Qt::KeyboardModifiers mods={}){
    const auto page=owner.page.first;
    auto axis=owner.panAxis();
    const int initialY=axis.value;
    const auto mode=w.mode;
    const int tick=w.tick(),track=w.track,slot=w.slot,selection=w.roll->selected;
    const auto tool=w.roll->tool;
    const auto expected=std::make_unique<Song>(w.song);
    const auto at=[&](QPoint d){
        const auto dt=int(std::lround(double(d.x())*owner.page.length/axis.width));
        const int pitchOrY=axis.value+int(std::lround(d.y()*axis.unitsPerPixel));
        const auto actual=owner.panAxis();
        if(owner.page.first==page-dt && actual.value==pitchOrY)return true;
        std::fprintf(stderr,"Pan: expected %d/%d, actual %d/%d, width %d -> %d, capture %d, focus %d\n",
                     page-dt,pitchOrY,owner.page.first,actual.value,axis.width,actual.width,
                     int(bool(owner.hand)),int(owner.hasFocus()));
        return false;
    };
    const auto untouched=[&]{
        return w.song==*expected && !w.history.canUndo() && !w.history.canRedo() &&
            !w.sound.playing() && w.sound.looping() && w.mode==mode && w.tick()==tick &&
            w.slot==slot && w.track==track && w.roll->tool==tool && w.roll->selected==selection &&
            !w.roll->drag && w.roll->sourcePreview<0 && !w.roll->seeking &&
            !w.arrange->range && !w.arrange->curve && !w.arrange->block;
    };
    auto press=[&]{
        // Escape and losing focus can finish a pending splitter layout.
        // Keep the original musical position, but measure the viewport at
        // each new press, never after movement or a trip past the edge.
        axis=owner.panAxis();
        if(axis.width<=0 || axis.value!=initialY || owner.page.first!=page ||
           !owner.rect().contains(start) || !untouched())return false;
        middle(owner,start,QEvent::MouseButtonPress,mods);
        return owner.hand && at({}) && owner.cursor().shape()==Qt::ArrowCursor;
    };
    CHECK(press());
    middle(owner,start+QPoint(1,0),QEvent::MouseMove,mods);
    CHECK(at({}) && owner.cursor().shape()==Qt::ArrowCursor);
    middle(owner,start+delta,QEvent::MouseMove,mods);
    CHECK(owner.cursor().shape()==Qt::ClosedHandCursor && at(delta) && untouched());
    middle(owner,start,QEvent::MouseMove,mods);CHECK(at({}));
    // Capture can move off-canvas and back. A clamp mustn't reset the origin.
    middle(owner,start+QPoint(100000,-20000),QEvent::MouseMove,mods);
    CHECK(owner.page.first==0 && owner.panAxis().value==
        (mode==View::Piano?LowestKey:w.arrange->scroll->maximum()));
    middle(owner,start+delta,QEvent::MouseMove,mods);
    CHECK(at(delta));
    key(owner,Qt::Key_Escape);
    CHECK(!owner.hand && at({}) && owner.cursor().shape()==Qt::ArrowCursor && untouched());
    middle(owner,start+delta,QEvent::MouseButtonRelease,mods);
    for(auto type:{QEvent::FocusOut,QEvent::WindowDeactivate,QEvent::UngrabMouse}){
        owner.window()->activateWindow();owner.setFocus(Qt::MouseFocusReason);workflow::pump();
        CHECK(press());
        middle(owner,start+delta,QEvent::MouseMove,mods);
        CHECK(at(delta));
        if(type==QEvent::FocusOut){
            QFocusEvent lost(type,Qt::OtherFocusReason);QApplication::sendEvent(&owner,&lost);
        }else{
            QEvent lost(type);QApplication::sendEvent(&owner,&lost);
        }
        middle(owner,start+delta,QEvent::MouseButtonRelease,mods);
        CHECK(!owner.hand && at({}) && owner.cursor().shape()==Qt::ArrowCursor && untouched());
    }
    owner.window()->activateWindow();owner.setFocus(Qt::MouseFocusReason);workflow::pump();
    CHECK(press());
    middle(owner,start+delta/2,QEvent::MouseMove,mods);
    middle(owner,start+delta,QEvent::MouseButtonRelease,mods);
    CHECK(!owner.hand && at(delta) && owner.cursor().shape()!=Qt::ClosedHandCursor && untouched());
    return 0;
}
int handSmoke(Window& w,const Song& finished,const QString& dir){
    using namespace workflow;
    auto many=std::make_unique<Song>(finished);
    for(int i=1;i<devices::Master;++i)CHECK(many->activate(i));
    many->cycle={PPQ,3*PPQ};
    CHECK(many->valid());w.load(*many);
    auto& r=*w.roll;
    auto& a=*w.arrange;
    w.resize(911,512);w.changeView(View::Piano);pump();
    CHECK(r.isVisible() && r.gridRect().width()>250);
    r.selected=w.clip().notes.at(7).id;
    const QPoint movement{73,61};
    for(auto tool:{Roll::Select,Roll::Draw,Roll::Erase,Roll::Glide}){
        r.changeTool(tool);
        r.pan(atBar(33));r.bases[0]=LowestKey;
        const auto p=r.noteRect(w.clip().notes.at(7)).center();
        CHECK(r.hit(p)==7 && !tryHand(w,r,p,movement,Qt::ControlModifier|Qt::ShiftModifier));
        // Grid stays aligned to absolute ticks after sub-grid pan.
        for(int t=atBar(33);t<atBar(34);t+=Step){
            CHECK(r.cellAt(r.xAt(t))==t/Step && r.cellAt(r.xAt(t)-1)==t/Step-1);
        }
        CHECK(r.horizontal->value()==r.page.first/Step);
    }
    r.changeTool(Roll::Draw);
    CHECK(!tryHand(w,r,{r.gridRect().center().x(),12},{-81,51}));
    CHECK(r.page.first%Step);
    const int placed=(r.page.first/Step+5)*Step;
    const auto point=r.noteRect({0,placed,Step,r.bases[0]+3,96}).center();
    tap(&r,point);CHECK(w.clip().notes.back().tick==placed && w.clip().notes.back().length%Step==0);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==*many && !w.history.canUndo());
    w.load(*many);pump();
    CHECK(a.isVisible() && a.scroll->maximum()>170);
    a.pan(atBar(32));a.scroll->setValue(0);
    CHECK(!tryHand(w,a,{a.xAt(atBar(35)),a.band(0).center().y()},{-67,-71}));
    CHECK(a.horizontal->value()==a.page.first/Step && a.page.first%Step);
    CHECK(a.tickAt(a.xAt(atBar(35)))==atBar(35));
    CHECK(!tryHand(w,a,{a.left()+130,5},{71,-95},Qt::AltModifier));
    CHECK(w.grab().save(dir+"/pan-arrange.png"));
    // A real press and release with no movement on the loop ruler is a no-op.
    const int at=a.page.first,y=a.scroll->value();
    tap(&a,{a.left()+40,4},Qt::MiddleButton);
    CHECK(!a.hand && a.page.first==at && a.scroll->value()==y && w.song==*many);
    std::puts("Middle drag: four tools, note/clip bodies and rulers; two axes, anchored return, capture loss and Escape; no edits");
    return 0;
}

int pianoStrip(Window& w,const QString& dir){
    using namespace workflow;
    auto fixture=std::make_unique<Song>(demo());
    fixture->scaleMode=2;fixture->scaleRoot=9;fixture->scaleSnap=true;
    w.load(*fixture);w.select(2,0);
    w.changeView(View::Piano);w.roll->changeTool(Roll::Draw);
    for(const auto size:{QSize(1440,900),QSize(911,512),QSize(820,512)}){
        auto prefs=w.prefs;prefs.touch=size.width()==820;w.applyPreferences(prefs);
        w.resize(size);pump();pump();
        CHECK(w.size()==size && w.roll->isVisible());
        const auto bar=w.tools->parentWidget();
        for(const auto* name:{"pianoEditBank","pianoGridBank","pianoViewBank"}){
            auto* group=dynamic_cast<KeyBank*>(bar->findChild<QWidget*>(name));
            CHECK(group && group->isVisible() && bar->rect().contains(group->geometry()));
            CHECK(group->height()==(prefs.touch?44:32));
            for(auto* child:group->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly)){
                if(!child->isVisible())continue;
                CHECK(group->rect().contains(child->geometry()));
                if(auto* keycap=dynamic_cast<Button*>(child)){
                    CHECK(keycap->hardware && keycap->banked && keycap->focusPolicy()!=Qt::NoFocus);
                    CHECK(w.childAt(keycap->mapTo(&w,keycap->rect().center()))==keycap);
                }
            }
        }
        CHECK(w.pencil->parentWidget()==w.selectTool->parentWidget());
        CHECK(w.scaleMode->parentWidget()==w.scaleSnap->parentWidget());
        CHECK(w.ghost->parentWidget()==w.keyButton->parentWidget());
        CHECK(w.phraseTitle->isVisible() && bar->rect().contains(w.phraseTitle->geometry()));
        const int edge=bar->mapTo(&w,QPoint(0,bar->height())).y();
        const auto file=dir+"/piano-"+QString::number(size.width());
        CHECK(w.grab(QRect(0,0,w.width(),edge+33)).save(file+"-bar.png"));
        CHECK(w.grab().save(file+".png"));
        w.selectTool->setFocus(Qt::TabFocusReason);pump();
        CHECK(w.selectTool->hasFocus() && w.selectTool->keyboard.visible(w.selectTool));
        key(*w.selectTool,Qt::Key_Space);
        CHECK(w.roll->tool==Roll::Select && !w.sound.playing());
        tap(w.pencil,w.pencil->rect().center());
        CHECK(w.roll->tool==Roll::Draw && !w.sound.playing());
        CHECK(w.song==*fixture && !w.history.canUndo());
    }
    return 0;
}

// Check pitch on the rendered samples, not only the UI label. Use coherent energy
// over a long steady note (C0 is just 16.35 Hz).
int checkAudio(const Song& song,const QString& dir,int start,int pitch){
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.first=start;spec.end=start+measure;
    const auto file=pathOf(dir+QString("/key-%1.wav").arg(pitch));
    exportSong(song,file,spec);
    auto wav=readWav(file);
    CHECK(wav && wav->rate==Rate && wav->channels==2 && wav->frames()==2*Rate);
    int peak=0;
    for(auto sample:wav->pcm)peak=std::max(peak,std::abs(int(sample)));
    CHECK(peak>256);
    const double hz=440.*std::exp2((pitch-69.)/12.);
    auto strength=[&](double f){
        double re=0.,im=0.;
        for(int i=Rate/20;i<Rate*3/2;++i){
            const auto phase=6.283185307179586*f*i/Rate;
            re+=wav->pcm[i*2]*std::cos(phase);
            im+=wav->pcm[i*2]*std::sin(phase);
        }
        return std::hypot(re,im);
    };
    const double target=strength(hz);
    CHECK(target>Rate*16. && target>3*strength(hz*.5) && target>3*strength(hz*1.5));
    std::printf("Bar %d: MIDI %d, %.3f Hz in PCM, %d frames, peak %d\n",start/measure+1,pitch,hz,wav->frames(),peak);
    return 0;
}
}
int pianoRangeSmoke(const QString& dir){
    using namespace workflow;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto folder=tmp.filePath("Studio");CHECK(QDir().mkpath(folder));
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),folder);
    auto& w=*owner;auto* a=w.arrange;auto* r=w.roll;
    w.resize(1440,900);w.show();w.activateWindow();pump();
    auto openAt=[&](int t){
        if(!a->isVisible())return false;
        const QPoint pos(a->xAt(t),a->band(a->rowFor(0)).center().y());
        sendMouse(a,pos,QEvent::MouseButtonDblClick);pump();
        return r->isVisible() && !a->isVisible() && w.track==0;
    };
    CHECK(workflow::legacySource(w,"lead") && openAt(0));
    CHECK(w.slot==0 && r->horizontal->isVisible() && r->page.first==0);
    CHECK(r->pitchName(12)=="C0" && r->pitchName(24)=="C1" &&
          r->pitchName(60)=="C4" && r->pitchName(107)=="B7");
    auto cell=[&](int local,int pitch){return r->noteRect({0,local,Step,pitch,0}).center();};
    auto scroll=[&](bool up){
        for(int i=0;i<34;++i)wheel(*r,0,up?120:-120);
        pump();
    };
    auto& row=w.song.tracks[0];
    tap(r,cell(0,60));
    CHECK(w.clip().notes.size()==1 && w.clip().notes.front().pitch==60 && cue(w));
    const auto first=w.clip().notes.front();
    scroll(false);
    CHECK(r->bases[0]==12 && r->pitchAt(cell(0,12))==12);
    // Regular chromatic notes, not a lane or transposed aliases.
    for(int k=0;k<6;++k){
        tap(r,cell((k+1)*PPQ,12+k));
        CHECK(w.clip().notes.back().pitch==12+k && cue(w));
    }
    CHECK(w.clip().notes.front()==first && r->hoverText(cell(PPQ,12)).contains("C0"));
    CHECK(w.grab().save(dir+"/low-octave.png"));
    auto before=w.song;
    const int initialTime=w.tick();
    wheel(*r,0,-120,Qt::ShiftModifier);
    CHECK(r->page.first>0 && w.song==before && r->bases[0]==12);
    wheel(*r,120,0);CHECK(r->page.first==0 && w.song==before);
    key(*r,Qt::Key_PageDown);CHECK(r->page.first==ClipTicks);
    key(*r,Qt::Key_PageUp);CHECK(r->page.first==0);
    r->horizontal->triggerAction(QAbstractSlider::SliderPageStepAdd);
    CHECK(r->page.first==ClipTicks && w.song==before);
    CHECK(jump(w,33) && r->page.first==atBar(33));
    CHECK(w.song==before && w.tick()==initialTime && w.song.cycle==Cycle{} && !w.slot);
    const auto c0=cell(atBar(33),12);
    CHECK(r->gridRect().contains(c0) && r->cellAt(c0.x())*Step==atBar(33));
    drag(r,c0,{r->xAt(atBar(34)),c0.y()});
    const auto& c=w.clip();
    CHECK(c.notes.size()==8 && c.notes.back().pitch==12 && c.notes.back().length==measure);
    CHECK(c.notes.back().tick==atBar(33) && c.notes.front()==first);
    CHECK(row.placements[0].source==atBar(34) && row.end(0)==atBar(34));
    CHECK(w.song.endTick()==atBar(34) && w.song.cycle==Cycle{} && r->passage().count==1);
    auto longPhrase=w.song;
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==before && r->page.first==atBar(33));
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==longPhrase);
    CHECK(w.grab().save(dir+"/measure-33.png"));
    scroll(true);CHECK(r->bases[0]+r->rows==108 && r->pitchAt(cell(atBar(33),107))==107);
    CHECK(jump(w,129) && r->page.first==atBar(129) && w.song==longPhrase);
    tap(r,cell(atBar(129),107));
    CHECK(c.notes.size()==9 && c.notes.back().pitch==107 && c.notes.back().tick==atBar(129));
    CHECK(c.notes.back().length==measure && cue(w) && c.notes.front()==first);
    CHECK(w.song.endTick()==atBar(130) && row.placements[0].source==row.end(0));
    CHECK(w.grab().save(dir+"/measure-129.png"));
    // The highest note cannot move above the actual top of the keyboard.
    key(*r,Qt::Key_Up);CHECK(c.notes.back().pitch==107);
    const auto finished=w.song;
    const auto centre=r->gridRect().center();
    const int anchor=r->cellAt(centre.x());
    wheel(*r,0,120,Qt::ControlModifier);CHECK(r->spanTicks()==ClipTicks/2);
    CHECK(std::abs(r->cellAt(centre.x())-anchor)<=1 && w.song==finished);
    key(*r,Qt::Key_0,Qt::ControlModifier);
    CHECK(r->isVisible() && !r->page.first && r->spanTicks()==atBar(130) && w.song==finished);
    CHECK(jump(w,129) && r->page.first==atBar(129) && w.song==finished);
    const auto path=dir+"/Piano-Range.ayaori";
    CHECK(w.saveAs(path));
    int schema=0;
    CHECK(readSong(pathOf(path),&schema)==finished && schema==14);
    w.newProject();CHECK(!w.song.trackCount());
    w.openFile(path);pump();CHECK(w.song==finished && a->isVisible());
    a->ensureTime(atBar(129));
    CHECK(openAt(atBar(129)+PPQ) && w.slot==0 && r->page.first==atBar(129));
    CHECK(r->gridRect().contains(cell(atBar(129),107)));
    CHECK(r->hit(cell(atBar(129),107))==8 && r->hoverText(cell(atBar(129),107)).contains("B7"));
    CHECK(jump(w,33) && r->gridRect().contains(cell(atBar(33),12)));
    CHECK(r->hit(cell(atBar(33),12))==7 && r->hoverText(cell(atBar(33),12)).contains("C0"));
    CHECK(w.song==finished && c.notes.front()==first);
    const auto plan=compile(w.song);
    CHECK(plan.tones.size()==9);
    for(const auto& n:c.notes){
        CHECK(std::any_of(plan.tones.begin(),plan.tones.end(),[&](const auto& voice){
            return voice.first==plan.clock.frame(n.tick) && voice.pitch==n.pitch;
        }));
    }
    CHECK(!checkAudio(w.song,dir,atBar(33),12) && !checkAudio(w.song,dir,atBar(129),107));
    ExportSpec midi;midi.encoding=Encoding::Midi1;exportSong(w.song,pathOf(dir+"/Piano-Range.mid"),midi);

    // Updating or navigating the piano roll does not alter a transport loop
    // or silently replace a linked phrase with a single long source.
    w.edit([&]{row.placements[0].source=ClipTicks;w.song.cycle={PPQ,3*PPQ};});
    const auto linked=w.song;
    CHECK(jump(w,33) && r->passage().origin==atBar(33));
    CHECK(w.phraseTitle->text().contains("pass 9 of 33"));
    key(*r,Qt::Key_PageDown);
    const auto blocked=cell(ClipTicks+2*PPQ,13);
    CHECK(r->gridRect().contains(blocked));tap(r,blocked);
    CHECK(w.song==linked && w.song.cycle==linked.cycle);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==finished);
    w.load(before);w.changeView(View::Piano);
    w.edit([&]{row.clips[1].notes.push_back({w.song.nextId++,0,Step,61,100});});
    const auto neighbour=w.song;
    CHECK(jump(w,33));tap(r,cell(atBar(33),r->bases[0]+3));
    CHECK(w.song==neighbour && row.clips[1].notes.front().pitch==61);
    CHECK(!handSmoke(w,finished,dir));
    CHECK(!pianoStrip(w,dir));
    std::puts("Eight octaves, pencil, measure 33/129 source growth, undo/redo, seek-free navigation, protection of adjacent and linked clips passed");
    return 0;
}
}
