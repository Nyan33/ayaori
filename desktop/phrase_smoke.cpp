// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "legacy_fixture.hpp"
#include "smoke_input.hpp"
#include "export.hpp"
#include <QDir>
#include <QTemporaryDir>
#include <QFocusEvent>
#include <QHideEvent>
#include <QTouchEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <cmath>

namespace ui {
namespace {
bool signal(const std::array<float,1024>& audio){
    return std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.001f;});
}

// Two identical generators. A pitch can be owned by the sequencer and
// auditioned at the same time. Cancelling preview must leave the mix intact.
int cancelAgainstTransport(Window& w,QPoint keyPoint){
    auto plan=compile(w.song);
    devices::Player ref(plan);
    w.sound.stop();w.sound.collect();w.sound.loop(false);CHECK(w.sound.start());
    sendMouse(w.roll,keyPoint,QEvent::MouseButtonPress);
    std::array<float,1024> played{},dry{};
    w.sound.pull(played.data(),512);ref.render(plan,0,512,dry.data());
    CHECK(signal(dry) && signal(played) && played!=dry);
    key(*w.roll,Qt::Key_Escape);
    CHECK(w.mode==View::Piano && w.sound.playing() && !w.roll->gesture());
    w.sound.pull(played.data(),512);ref.render(plan,512,512,dry.data());
    CHECK(signal(dry) && played==dry);
    sendMouse(w.roll,keyPoint,QEvent::MouseButtonRelease);
    w.stop();return 0;
}

int auditionAndPencil(Window& w){
    auto* roll=w.roll;
    const auto voice=w.song.tracks[0];
    CHECK(roll->tool==Roll::Draw && w.track==1 && w.clip().notes.empty());
    const auto cell=[&](int i,int pitch){return roll->noteRect({0,i*Step,Step,pitch,0}).center();};
    // Exactly seven presses. None of the toolbar buttons are needed.
    for(const auto [step,pitch]:{std::pair{0,60},{4,63},{8,67},{12,70}}){
        tap(roll,cell(step,pitch));
        std::array<float,1024> cue{};
        w.sound.pull(cue.data(),512);
        CHECK(signal(cue) && !w.sound.playing() && roll->tool==Roll::Draw);
        w.sound.collect();
    }
    CHECK(w.clip().notes.size()==4);
    drag(roll,cell(8,67),cell(8,68));
    CHECK(w.clip().notes[2].pitch==68);
    tap(roll,cell(4,63),Qt::RightButton);
    CHECK(w.clip().notes.size()==3 && w.clip().notes[1].pitch==68);
    const auto three=w.song;
    tap(roll,cell(24,65));
    const auto phrase=w.song;
    CHECK(w.clip().notes.size()==4 && roll->tool==Roll::Draw && w.song.tracks[0]==voice);
    CHECK(w.clip().notes[3].pitch==65 && w.clip().notes[3].tick==24*Step);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==three);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==phrase);

    key(*roll,Qt::Key_V);CHECK(roll->tool==Roll::Select);
    tap(roll,cell(0,60),Qt::RightButton);
    tap(roll,cell(28,66));CHECK(w.song==phrase);
    key(*roll,Qt::Key_B);
    // Select and erase only the upper voice when both tracks overlap.
    tap(roll,cell(0,60),Qt::RightButton);
    CHECK(w.clip().notes.size()==3 && w.song.tracks[0]==voice);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==phrase);
    CHECK(!cancelAgainstTransport(w,cell(0,60)) && w.song==phrase);
    // The first click of a double click selects. The second opens the one
    // editable note, not the guide behind it. Cancel does not add history.
    auto properties=[&](bool accept){
        bool shown=false;
        tap(roll,cell(0,60));
        QTimer::singleShot(0,roll,[&]{
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            auto* velocity=d->findChild<QSpinBox*>("noteVelocity");
            auto* length=d->findChild<QSpinBox*>("noteLength");
            auto* pan=d->findChild<QSpinBox*>("notePan");
            auto* fine=d->findChild<QSpinBox*>("noteFine");
            if(!velocity||!length||!pan||!fine){d->reject();return;}
            shown=d->objectName()=="noteProperties";
            velocity->setValue(43);length->setValue(3*Step);pan->setValue(-20);fine->setValue(12);
            if(accept)d->accept();else d->reject();
        });
        sendMouse(roll,cell(0,60),QEvent::MouseButtonDblClick);
        w.activateWindow();roll->setFocus();QApplication::processEvents();
        return shown;
    };
    CHECK(properties(false) && w.song==phrase);
    CHECK(properties(true) && w.clip().notes[0].velocity==43 && w.clip().notes[0].fine==12 &&
          w.clip().notes[0].pan==-20 && w.clip().notes[0].length==3*Step && w.song.tracks[0]==voice);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==phrase);
    tap(roll,cell(0,60)); // restore the last picked length and velocity

    for(auto end:{QEvent::WindowDeactivate,QEvent::FocusOut,QEvent::Hide,QEvent::TouchCancel}){
        sendMouse(roll,cell(28,67),QEvent::MouseButtonPress);
        CHECK(roll->gesture());
        if(end==QEvent::FocusOut){QFocusEvent event(end);QApplication::sendEvent(roll,&event);}
        if(end==QEvent::WindowDeactivate){QEvent event(end);QApplication::sendEvent(roll,&event);}
        if(end==QEvent::Hide){QHideEvent event;QApplication::sendEvent(roll,&event);}
        if(end==QEvent::TouchCancel){QTouchEvent event(end);QApplication::sendEvent(roll,&event);}
        sendMouse(roll,cell(28,67),QEvent::MouseButtonRelease);
        std::array<float,1024> cue{};w.sound.pull(cue.data(),512);w.sound.collect();
        CHECK(!signal(cue) && !roll->gesture() && w.song==phrase);
    }
    sendMouse(roll,cell(8,68),QEvent::MouseButtonPress);
    sendMouse(roll,{-40,-5},QEvent::MouseButtonRelease);
    CHECK(!roll->gesture() && w.song==phrase);
    sendMouse(roll,{roll->gridRect().right()-2,7},QEvent::MouseButtonPress);
    CHECK(roll->sourcePreview>0);key(*roll,Qt::Key_Escape);
    CHECK(!roll->gesture() && w.mode==View::Piano && w.song==phrase);

    // Time snap is independent of remembered length (1/16 on a 1/4 grid).
    auto edge=roll->noteRect(w.clip().notes.front());
    drag(roll,{edge.right()-1,edge.center().y()},
         {edge.right()-1-int(std::lround(3*roll->gridRect().width()/64.)),edge.center().y()});
    CHECK(w.clip().notes.front().length==Step);
    w.gridSnap->setCurrentIndex(2);w.gridSnap->activated(2);
    tap(roll,cell(19,67));CHECK(w.clip().notes.back().tick==16*Step && w.clip().notes.back().length==Step);
    const auto beforeCopy=w.song;
    drag(roll,cell(16,67),cell(20,67),Qt::ShiftModifier);
    CHECK(w.clip().notes.size()==6 && w.clip().notes.back().tick==20*Step);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==beforeCopy);
    tap(roll,cell(20,67));tap(roll,cell(24,67));
    const auto beforeSweep=w.song;
    sendMouse(roll,cell(16,67),QEvent::MouseButtonPress,Qt::RightButton);
    sendMouse(roll,cell(24,67),QEvent::MouseButtonRelease,Qt::RightButton);
    CHECK(w.clip().notes.size()==4 && w.song.tracks[0]==voice);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==beforeSweep);
    for(int i=0;i<4;++i)key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(w.song==phrase);
    w.gridSnap->setCurrentIndex(0);w.gridSnap->activated(0);
    return 0;
}

int bounced(const Song& song,const QString& dir,int rate){
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.rate=rate;spec.end=8*PPQ;
    auto path=pathOf(dir+QString("/Lead-%1.wav").arg(rate));
    exportSong(song,path,spec);
    auto wav=readWav(path);
    const int frames=rate*4;
    CHECK(wav && wav->rate==rate && wav->frames()==frames && wav->channels==2);
    // No device I/O: feed the same callback a plan with the test rate.
    // 176400 frames = 344 full blocks + 272, so a 512-frame pull must
    // wrap and emit exactly the first 240 frames of the next pass.
    auto live=std::make_unique<Sound>(true);
    live->publish(compile(song,rate));live->loop(true);CHECK(live->start());
    live->monitor.focus=1;
    auto dry=std::make_unique<Song>(song);
    dry->rack.bus[1]={};
    devices::Stream bypass(*dry,rate);
    std::array<float,1024> played{},clean{};
    int peak=0,different=0,wraps=0;
    for(int pos=0;pos<2*frames+512;pos+=512){
        live->pull(played.data(),512);
        if(pos<frames)bypass.render(pos,512,clean.data());
        for(int i=0;i<512;++i){
            if(pos+i && (pos+i)%frames==0)++wraps;
            for(int c=0;c<2;++c){
                const int reference=wav->pcm[2*((pos+i)%frames)+c];
                const int actual=quantize(played[i*2+c]);
                CHECK(std::abs(actual-reference)<=1);
                peak=std::max(peak,std::abs(reference));
                if(pos+i<frames && std::abs(actual-quantize(clean[i*2+c]))>1)++different;
            }
        }
        CHECK(live->position()==(pos+512)%frames);
    }
    CHECK(peak>256 && different>100 && wraps==2);
    std::printf("Lead @%d: %d PCM16 stereo frames, two exact wraps (%d + %d), peak=%d, wet/dry changes=%d\n",
                rate,frames,frames%512,(512-frames%512)%512,peak,different);
    return 0;
}
} // namespace

int phraseSmoke(const QString& dir){
    using namespace workflow;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto folder=tmp.filePath("Studio");CHECK(QDir().mkpath(folder));
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),folder);
    auto& w=*owner;auto* a=w.arrange;auto* r=w.roll;
    w.resize(1440,900);w.show();w.activateWindow();pump();
    CHECK(w.song.trackCount()==0 && a->isVisible());
    auto openAt=[&](int t,int tick){
        if(!a->isVisible())return false;
        const QPoint point(a->xAt(tick),a->band(a->rowFor(t)).center().y());
        sendMouse(a,point,QEvent::MouseButtonDblClick);pump();
        return r->isVisible() && !a->isVisible() && w.track==t;
    };
    auto cell=[&](int i,int pitch){return r->noteRect({0,i*Step,Step,pitch,0}).center();};
    CHECK(workflow::legacySource(w,"lead") && openAt(0,0));
    tap(r,cell(0,60));tap(r,cell(8,67));tap(r,cell(16,63));
    key(w,Qt::Key_F7);
    CHECK(openAt(0,ClipTicks+PPQ) && w.slot==1);
    // B begins before the chosen pass, continues into it, then changes chord.
    tap(r,cell(20,65));tap(r,cell(20,68));tap(r,cell(30,71));tap(r,cell(32,64));tap(r,cell(32,67));tap(r,cell(48,65));
    const auto reference=w.song.tracks[0];key(w,Qt::Key_F7);
    CHECK(workflow::legacySource(w,"lead") && w.trackTitle(1)=="Lead 2" && openAt(1,0));
    CHECK(w.trackTitle(0)=="Lead" && !w.slot);
    CHECK(!auditionAndPencil(w));
    const auto melody=w.clip();
    w.scaleMode->setCurrentIndex(2);w.scaleMode->activated(2);
    CHECK(w.song.scaleRoot==0 && w.song.scaleMode==2 && !w.song.scaleSnap);
    CHECK(r->pitchName(63)=="E♭4" && r->pitchName(68)=="A♭4" && r->pitchName(70)=="B♭4");
    CHECK(w.clip()==melody && w.song.tracks[0]==reference);
    const auto g=r->gridRect();
    tap(r,{g.x()+g.width()/2,9},Qt::RightButton);
    CHECK(w.song.tracks[1].placements[0].source==8*PPQ);
    key(w,Qt::Key_F7);
    const auto box=a->cell(1,0);
    drag(a,{box.right()-1,box.center().y()},{a->xAt(SongTicks)-1,box.center().y()});
    CHECK(w.song.tracks[1].placements[0].length==SongTicks);
    const auto pos=w.tick();const int scroll=a->scroll->value();const int zoom=r->rows;
    CHECK(openAt(1,28*PPQ) && !w.slot && w.tick()==pos);
    auto pass=r->passage();
    CHECK(pass.first==24*PPQ && pass.end==SongTicks && pass.index==4 && pass.count==4 && r->localTime()==-1);
    CHECK(w.phraseTitle->isVisible() && w.phraseTitle->text().contains("Lead 2") &&
          w.phraseTitle->text().contains("Bars 7–8") && w.phraseTitle->text().contains("pass 4 of 4"));
    CHECK(r->guides.size()==4 && r->guides[0].tick==0 && r->guides[0].pitch==71 &&
          r->guides[0].length==2*Step);
    CHECK(r->guides[1].pitch==64 && r->guides[2].pitch==67 && r->guides[3].tick==4*PPQ);
    const auto linked=w.song;
    tap(r,cell(16,65),Qt::RightButton);CHECK(w.song==linked);
    tap(r,cell(28,63));CHECK(w.clip().notes.size()==5 && w.song.tracks[0]==reference);
    int voices=0;
    forEachPlacedNote(w.song,1,[&](const Note& n,int tick,int){
        if(n.id==w.clip().notes.back().id && tick%(8*PPQ)==7*PPQ)++voices;
    });
    CHECK(voices==4);key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==linked);
    CHECK(w.grab().save(dir+"/linked.png"));
    CHECK(r->spanTicks()==8*PPQ);
    sendMouse(r,{g.right()-3,9},QEvent::MouseButtonDblClick);
    CHECK(r->spanTicks()==ClipTicks && w.song==linked);
    sendMouse(r,{g.x()+g.width()/2,9},QEvent::MouseButtonDblClick);
    CHECK(r->spanTicks()==8*PPQ && w.song==linked);
    tap(r,{g.x()+g.width()/2,9});
    CHECK(w.tick()==28*PPQ && r->localTime()==4*PPQ);
    key(w,Qt::Key_F7);CHECK(a->isVisible() && a->scroll->value()==scroll && r->rows==zoom);
    key(w,Qt::Key_F7);CHECK(r->passage().index==4 && r->guides.size()==4);
    w.resize(911,512);pump();
    CHECK(w.size()==QSize(911,512) && w.phraseTitle->width()>=84);
    CHECK(w.grab().save(dir+"/linked-compact.png"));
    w.resize(1440,900);pump();key(w,Qt::Key_F7);
    // The timeline is 32 quarter notes: 16 bars at 2/4, 8 at 4/4.
    // Tick-to-pass mapping must use the active meter and actual source.
    w.edit([&]{w.song.meter.set({0,2,4});w.song.tracks[1].placements[0].source=4*PPQ;});
    CHECK(w.song.meter.tick({12,1,0})==22*PPQ && openAt(1,22*PPQ));
    pass=r->passage();
    CHECK(pass.first==20*PPQ && pass.end==24*PPQ && pass.index==6 && pass.count==8);
    CHECK(w.phraseTitle->text().contains("Bars 11–12") && w.phraseTitle->text().contains("pass 6 of 8"));
    CHECK(r->guides.size()==3 && r->guides[0].tick==PPQ && r->guides[0].pitch==65 &&
          r->guides[1].pitch==68 && r->guides[2].length==2*Step);
    CHECK(w.grab().save(dir+"/bar-12-in-2-4.png"));
    key(w,Qt::Key_F7);CHECK(a->isVisible() && a->scroll->value()==scroll && r->rows==zoom);
    CHECK(w.song.tracks[0]==reference);
    w.undo();CHECK(w.song==linked);
    w.stop();
    drag(a,{a->xAt(0),27},{a->xAt(8*PPQ),27},Qt::ControlModifier);
    CHECK((w.song.cycle==Cycle{0,8*PPQ}));
    const auto id=w.placeAutomation({Param::Gain,2});
    CHECK(id && w.song.clipById(id)->lane==1);
    QTimer::singleShot(0,&w,[&]{
        auto* panel=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!panel)return;
        auto* list=panel->findChild<QListWidget*>("points");
        auto* value=panel->findChild<QSpinBox*>("value");
        list->setCurrentRow(0);value->setValue(20);
        panel->findChild<QPushButton*>("update")->click();
        list->setCurrentRow(1);value->setValue(60);
        panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    });
    sendMouse(a,a->automationRect(id).center(),QEvent::MouseButtonDblClick);pump();
    CHECK(w.song.value({Param::Gain,2},4*PPQ)==40);
    CHECK(w.song.value({Param::Gain,1},4*PPQ)==reference.gain && w.song.tracks[0]==reference);
    w.activateWindow();w.setFocus();pump();key(w,Qt::Key_F9);
    CHECK(w.mixer->isVisible() && w.mixer->selectedBus()==1);
    CHECK(choose(w,w.findChild<QAbstractButton*>("addFx"),"delay"));
    CHECK(w.song.rack.bus[1].count==1 && !w.song.rack.bus[0].count && !w.song.rack.bus[devices::Master].count);
    const auto file=dir+"/Linked-Lead.ayaori";CHECK(w.saveAs(file));
    const auto saved=std::make_unique<Song>(w.song);
    key(w,Qt::Key_N,Qt::ControlModifier);CHECK(!w.song.trackCount());
    w.openFile(file);pump();CHECK(w.song==*saved && w.track==0 && !w.history.canUndo());
    CHECK(w.song.tracks[0]==reference && openAt(1,28*PPQ) && r->passage().index==4);
    CHECK(!bounced(w.song,dir,48000));CHECK(!bounced(w.song,dir,44100));
    std::puts("Seven-press Draw, safe Select, linked passage, projected chords, second-track gain and FX verified");
    return 0;
}
}
