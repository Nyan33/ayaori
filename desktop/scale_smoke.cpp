// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "drum_labels.hpp"
#include <QMenu>
#include "smoke_input.hpp"
#include <QDir>
#include <QTemporaryDir>

namespace ui {
int scaleSmoke(const QString& dir) {
    CHECK(!dir.isEmpty()&&QDir().mkpath(dir));
    QTemporaryDir root;CHECK(root.isValid());
    auto window=std::make_unique<Window>(true,root.filePath("local.json"),root.path());
    auto& w=*window;
    w.resize(1440,900);
    w.show(); w.activateWindow(); QApplication::processEvents();
    CHECK(w.mode==View::Arrange && !w.rollBox->isVisible());
    auto fresh=Song::blank(w.prefs.initialBpm);fresh.minimumTicks=0;
    CHECK(w.song==fresh);
    CHECK(!w.history.canUndo());
    CHECK(!w.findChild<QComboBox*>("clips"));
    // An ordinary loaded track, not a special scale-editor fixture.
    Song s;
    auto& first=s.tracks[2].clips[0];
    first.notes={{s.nextId++,0,2*Step,61,83},{s.nextId++,2*Step,2*Step,65,86},
                 {s.nextId++,4*Step,4*Step,69,101},{s.nextId++,10*Step,2*Step,72,86},
                 {s.nextId++,12*Step,3*Step,71,81},{s.nextId++,16*Step,4*Step,69,97}};
    w.load(s);w.select(2,0);
    key(w,Qt::Key_F7);
    CHECK(w.roll->isVisible() && !w.arrange->isVisible());
    CHECK(!w.scaleSnap->isEnabled() && !w.scaleRoot->isEnabled());
    CHECK(w.scaleMode->count()==16 && w.scaleRoot->count()==12);
    for(auto* box:{w.scaleRoot,w.scaleMode,w.gridSnap}){
        CHECK(box->isVisible() && box->cursor().shape()==Qt::ArrowCursor && box->height()==32);
        for(int i=0;i<box->count();++i)
            CHECK(box->fontMetrics().horizontalAdvance(box->itemText(i))<=box->width()-42);
    }
    for(int pc=0;pc<12;++pc)for(int mode=0;mode<w.scaleMode->count();++mode)
        CHECK(w.scaleRoot->fontMetrics().horizontalAdvance(tonicName(pc,mode))<=w.scaleRoot->width()-42);
    for(auto* b:w.tools->parentWidget()->findChildren<QToolButton*>())
        if(auto* key=dynamic_cast<Button*>(b))CHECK(key->hardware && key->cursor().shape()==Qt::ArrowCursor);
    auto choose=[&](QComboBox* box, int index){
        box->setFocus();
        box->setCurrentIndex(index);box->activated(index);QApplication::processEvents();
    };
    choose(w.scaleMode,2);choose(w.scaleRoot,9);
    CHECK(w.song.scaleRoot==9 && w.song.scaleMode==2 && !w.song.scaleSnap);
    CHECK(w.clip()==first);
    auto pos=[&](int step,int pitch){return w.roll->noteRect({0,step*Step,Step,pitch,0}).center();};
    tap(w.roll,pos(24,61));
    CHECK(w.clip().notes.back().pitch==61);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.clip()==first);
    tap(w.scaleSnap,w.scaleSnap->rect().center());
    CHECK(w.scaleSnap->isChecked() && w.song.scaleSnap && w.clip()==first);
    auto roll=w.roll;
    sendMouse(roll,pos(28,66),QEvent::MouseMove,Qt::NoButton);
    CHECK(roll->cursor().shape()==Qt::ArrowCursor);
    tap(roll,pos(24,61));CHECK(w.clip().notes.back().pitch==60);
    CHECK(roll->hoverText(pos(24,60)).contains("Velocity"));
    CHECK(roll->hoverText(pos(32,60)).isEmpty());
    auto pitchEdited=w.song;
    key(*roll,Qt::Key_Up);CHECK(w.clip().notes.back().pitch==62);
    key(*roll,Qt::Key_Down);CHECK(w.song==pitchEdited);
    // Horizontal edits leave an existing intentional accidental alone.
    drag(roll,pos(0,61),pos(32,61));
    CHECK(w.clip().notes.front().pitch==61 && w.clip().notes.front().tick==32*Step);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==pitchEdited);
    drag(roll,pos(24,60),pos(24,61));CHECK(w.clip().notes.back().pitch==62);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==pitchEdited);
    key(*roll,Qt::Key_S);CHECK(roll->tool==Roll::Glide);
    drag(roll,pos(24,63),pos(26,63),Qt::AltModifier);
    CHECK(w.clip().notes.back().slides.size()==1 && w.clip().notes.back().slides[0].pitch==62);
    CHECK(roll->cursor().shape()==Qt::ArrowCursor);
    key(*roll,Qt::Key_V);
    auto source=w.song;
    auto messages=w.findChildren<QLabel*>();
    for(auto* item:messages)CHECK(!item->isVisible() || !item->text().contains("Length  "));
    CHECK(w.saveAs(root.filePath("melody.ayaori")));
    w.newProject();CHECK(w.song.scaleMode==0 && !w.song.scaleSnap && !w.rollBox->isVisible());
    w.openFile(root.filePath("melody.ayaori"));CHECK(w.song==source);
    w.select(2,0);key(w,Qt::Key_F7);
    CHECK(w.scaleRoot->currentIndex()==9 && w.scaleMode->currentIndex()==2 && w.scaleSnap->isChecked());
    auto gridHeight=roll->gridRect().height();
    auto velocityToggle=QPoint(15,roll->gridRect().bottom()+12);
    tap(roll,velocityToggle);
    CHECK(!roll->velocityLane && roll->gridRect().height()>gridHeight && w.song==source);
    tap(roll,{15,roll->gridRect().bottom()+12});
    CHECK(roll->velocityLane && roll->gridRect().height()==gridHeight && w.song==source);
    auto take=[&](QString view){
        QApplication::processEvents();
        return w.grab().save(dir+"/"+view+".png");
    };
    CHECK(take("scale"));
    auto pref=w.prefs;pref.touch=true;w.applyPreferences(pref);w.resize(860,548);
    CHECK(take("touch-scale"));
    CHECK(w.scaleRoot->height()==44 && w.scaleMode->height()==44 && w.gridSnap->height()==44);
    for(auto* item:w.tools->parentWidget()->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly))
        CHECK(!item->isVisible() || w.tools->parentWidget()->rect().contains(item->geometry()));
    CHECK(w.song==source);
    auto p=compile(w.song);
    CHECK(std::any_of(p.tones.begin(),p.tones.end(),[](const auto& t){
        return t.track==2 && t.pitch==60 && t.glide;
    }));
    choose(w.scaleMode,0);
    CHECK(!w.song.scaleSnap && !w.scaleSnap->isEnabled() && w.song.tracks==source.tracks);
    key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(w.song==source && w.scaleSnap->isChecked());
    // The reported UX regression is in the host, so exercise its keyboard hit
    // geometry even when the optional, separately released DSP is not installed.
    auto kit=std::make_unique<Song>(Song::blank(w.prefs.initialBpm));
    CHECK(kit->activate(3) && kit->activate(5));
    AyBinding binding;binding.id="org.ayaori.blanc-forge";binding.binarySha=std::string(64,'a');binding.state={1};
    kit->tracks[3].ay.binding=std::make_shared<AyBinding>(binding);
    binding.id="org.ayaori.kinu";kit->tracks[5].ay.binding=std::make_shared<AyBinding>(binding);
    kit->tracks[5].name="Blanc Forge"; // renaming a synth never changes its keyboard
    kit->scaleMode=1;kit->scaleSnap=true;
    w.load(*kit);w.select(3,0);w.changeView(View::Piano);workflow::pump();
    auto labelAt=[&](int p){return roll->hoverText({14,roll->noteRect({0,0,Step,p,0}).center().y()});};
    for(int p:{36,38,42,46})CHECK(labelAt(p).startsWith(forgeKeyName(p)+" · "));
    CHECK(labelAt(36)=="Kick · C2" && labelAt(38)=="Snare · D2");
    CHECK(labelAt(42).startsWith("Closed hi-hat") && labelAt(46).startsWith("Open hi-hat"));
    CHECK(labelAt(39)==roll->pitchName(39) && roll->scale().nearest(42)==42);
    auto* names=roll->viewKey->menu()->findChild<QAction*>("drumNames");CHECK(names);
    roll->viewKey->menu()->aboutToShow();CHECK(names->isEnabled() && names->isChecked());
    names->trigger();CHECK(labelAt(36)=="C2");
    names->trigger();CHECK(labelAt(36)=="Kick · C2" && w.song==*kit);
    const auto base=roll->bases[3];roll->bases[3]=66;
    CHECK(labelAt(67).startsWith("Kick center") && labelAt(76).startsWith("Snare center"));
    roll->bases[3]=base;
    CHECK(take("forge-keys-touch"));pref.touch=false;w.applyPreferences(pref);w.resize(1440,900);
    workflow::pump();CHECK(take("forge-keys"));
    w.select(5,0);roll->bases[5]=30;
    roll->viewKey->menu()->aboutToShow();CHECK(!names->isEnabled());
    CHECK(labelAt(36)=="C2" && roll->scale().nearest(42)!=42);
    CHECK(w.song==*kit);
    std::puts("Scale and instrument labels: separate melodic and percussion tracks, blank MIDI holes, positional keys, view toggle, touch and desktop passed");
    return 0;
}
}
