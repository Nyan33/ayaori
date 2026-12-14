// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "legacy_fixture.hpp"
#include "smoke_input.hpp"
#include "export.hpp"
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtEndian>
#include <cmath>

namespace ui {
namespace {
constexpr int measure=4*PPQ;
constexpr int start(int b){return (b-1)*measure;}
void refocus(Window& w){
    w.activateWindow();w.setFocus();workflow::pump();
}
bool inputBar(Window& w,int number,auto command){
    refocus(w);bool ok=false;
    QTimer::singleShot(0,&w,[&]{
        auto* d=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        d->setIntValue(number);ok=d->intValue()==number;d->accept();
    });
    command();refocus(w);
    return ok;
}
bool navigate(Window& w,int b){
    return inputBar(w,b,[&]{key(w,Qt::Key_G,Qt::ControlModifier);})
        && w.tick()==start(b) && w.arrange->isVisible();
}
bool adjust(Window& w,QPoint hit,const QString& id,int n){
    bool ok=false;
    QTimer::singleShot(0,&w,[&]{
        auto* m=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!m)return;
        for(auto* item:m->actions())if(item->objectName()==id){
            m->close();
            ok=inputBar(w,n,[&]{item->trigger();});
            return;
        }
        m->close();
    });
    tap(w.arrange,hit,Qt::RightButton);refocus(w);return ok;
}
void wheel(Window& w,int at,int y,Qt::KeyboardModifier mod){
    auto* a=w.arrange;
    QPoint p(a->xAt(at),a->head()-2);
    QWheelEvent event(p,a->mapToGlobal(p),{},QPoint(0,y),Qt::NoButton,mod,Qt::NoScrollPhase,false);
    QApplication::sendEvent(a,&event);
}
bool bounce(Window& w,const QString& path,bool midi,int range,int first=1,int last=1,QString proof={}){
    bool ok=false;
    QTimer watch;watch.setSingleShot(true);
    QObject::connect(&watch,&QTimer::timeout,&w,[&]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();
    });
    watch.start(75000);
    QTimer::singleShot(0,&w,[&]{
        auto* dialog=QApplication::activeModalWidget();
        if(!dialog || dialog->objectName()!="exportDialog")return;
        auto* format=dialog->findChild<QComboBox*>("format");
        auto* area=dialog->findChild<QComboBox*>("range");
        auto* from=dialog->findChild<QSpinBox*>("firstBar");
        auto* to=dialog->findChild<QSpinBox*>("lastBar");
        auto* line=dialog->findChild<QLineEdit*>("destination");
        auto* button=dialog->findChild<QPushButton*>("render");
        if(!format || !area || !from || !to || !line || !button || area->findData(range)<0){
            dialog->close();return;
        }
        format->setCurrentIndex(midi?3:0);
        area->setCurrentIndex(area->findData(range));
        if(range==2){
            from->setValue(first);to->setValue(last);
            if(from->value()!=first || to->value()!=last){dialog->close();return;}
        }
        line->setText(path);workflow::pump();
        if(!proof.isEmpty()&&!dialog->grab().save(proof)){dialog->close();return;}
        ok=true;button->click();
    });
    w.exportFile();watch.stop();refocus(w);
    return ok && QFileInfo(path).size()>16;
}
int compareLoop(const Song& song,const QString& file,int rate){
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.rate=rate;
    spec.first=song.cycle.first;spec.end=song.cycle.end;
    if(rate!=Rate)exportSong(song,pathOf(file),spec);
    auto wav=readWav(pathOf(file));
    const int frames=4*rate,startFrame=rate*2*128;
    CHECK(wav && wav->rate==rate && wav->frames()==frames && wav->channels==2);
    auto live=std::make_unique<Sound>(true);
    live->publish(compile(song,rate));live->loop(true);live->seek(startFrame);CHECK(live->start());
    std::array<float,1024> played{};
    int peak=0,wraps=0;
    for(int pos=0;pos<2*frames+512;pos+=512){
        live->pull(played.data(),512);
        for(int i=0;i<512;++i){
            if(pos+i && (pos+i)%frames==0)++wraps;
            for(int c=0;c<2;++c){
                const int reference=wav->pcm[2*((pos+i)%frames)+c];
                const int actual=quantize(played[i*2+c]);
                CHECK(std::abs(actual-reference)<=1);
                peak=std::max(peak,std::abs(reference));
            }
        }
        CHECK(live->position()==startFrame+(pos+512)%frames);
    }
    CHECK(peak>256 && wraps==2);
    std::printf("Bar 129 @ %d Hz: %d frames, two exact wraps (%d + %d), peak=%d\n",
        rate,frames,frames%512,(512-frames%512)%512,peak);
    return 0;
}
int trimmedRepeat(Window& w,const QString& dir){
    // Load the historical drum voice directly: it need not be offered as
    // a new-project instrument. Perform the edits with real widget events.
    auto song=Song::blank(136);
    song.minimumTicks=0;
    CHECK(song.activate(0));
    w.load(std::move(song));refocus(w);
    auto* a=w.arrange;
    auto* r=w.roll;
    const auto at=[&](int t){return QPoint(a->xAt(t),a->cell(0,0).center().y());};
    const auto edge=[&]{return QPoint(a->cell(0,0).right()-1,a->cell(0,0).center().y());};
    sendMouse(a,at(PPQ),QEvent::MouseButtonDblClick);workflow::pump();
    CHECK(r->isVisible());
    tap(r,r->noteRect({0,0,Step,36,0}).center());
    tap(r,r->noteRect({0,2*PPQ,Step,38,0}).center());
    key(w,Qt::Key_F7);
    CHECK(w.clip().notes.size()==2);
    const auto original=w.clip();
    const auto& p=w.song.tracks[0].placements[0];
    drag(a,edge(),at(measure));
    CHECK(p.length==measure && p.source==ClipTicks);
    const auto cut=p;
    drag(a,edge(),at(2*measure));
    CHECK(p.length==2*measure && p.source==ClipTicks);
    drag(a,edge(),at(5*measure));
    CHECK(p.length==5*measure && p.source==ClipTicks);
    int attacks=0;
    forEachPlacedNote(w.song,0,[&](const Note&,int,int){++attacks;});
    CHECK(attacks==4);
    w.undo();w.undo();CHECK(p==cut);
    CHECK(adjust(w,at(PPQ),"repeatPattern",4));
    CHECK(p.length==ClipTicks && p.source==ClipTicks);
    w.undo();CHECK(p==cut);
    sendMouse(a,edge(),QEvent::MouseButtonPress);
    QMouseEvent move(QEvent::MouseMove,at(ClipTicks),a->mapToGlobal(at(ClipTicks)),
                     Qt::NoButton,Qt::LeftButton,Qt::ShiftModifier);
    QApplication::sendEvent(a,&move);
    CHECK(a->block && a->block->draft.source==measure && p==cut);
    key(*a,Qt::Key_Escape);
    sendMouse(a,at(ClipTicks),QEvent::MouseButtonRelease);
    CHECK(!a->block && p==cut);
    drag(a,edge(),at(ClipTicks),Qt::ShiftModifier);
    CHECK(p.source==measure && p.length==ClipTicks && w.clip()==original);
    const auto repeated=p;
    w.undo();CHECK(p==cut);
    w.undo(true);CHECK(p==repeated);
    w.undo();CHECK(adjust(w,at(PPQ),"repeatVisiblePattern",4));
    CHECK(p==repeated && w.clip()==original);
    const auto path=dir+"/Repeat.ayaori";
    CHECK(w.saveAs(path));
    w.newProject();w.openFile(path);refocus(w);
    CHECK(p==repeated && w.clip()==original && w.song.bpm==136);
    CHECK(w.grab().save(dir+"/Repeat.png"));
    ExportSpec spec;spec.encoding=Encoding::Pcm16;
    const auto output=pathOf(dir+"/Repeat.wav");
    exportSong(w.song,output,spec);
    const auto wav=readWav(output);
    CHECK(wav && wav->rate==Rate && wav->channels==2 && wav->frames()==w.clock.frame(ClipTicks));
    auto live=std::make_unique<Sound>(true);
    live->publish(compile(w.song));live->loop(false);CHECK(live->start());
    std::array<int,4> peaks{};
    std::array<float,2*257> played{};
    for(int pos=0,bar=0;pos<wav->frames();pos+=257){
        const int count=std::min(257,int(wav->frames())-pos);
        live->pull(played.data(),count);
        for(int i=0;i<count;++i){
            if(pos+i>=w.clock.frame((bar+1)*measure))++bar;
            for(int c=0;c<2;++c){
                const int sample=wav->pcm[(pos+i)*2+c];
                CHECK(std::abs(sample-quantize(played[i*2+c]))<=1);
                peaks[bar]=std::max(peaks[bar],std::abs(sample));
            }
        }
    }
    for(int peak:peaks)CHECK(peak>256);
    std::printf("Trimmed repeat, 136 BPM, 48 kHz, block 257, WAV peaks: %d %d %d %d\n",
                peaks[0],peaks[1],peaks[2],peaks[3]);
    // Hidden material survives the marker change. Restore it on the ruler.
    w.edit([&]{
        w.song.tracks[0].placements[0].source=ClipTicks;
        w.clip().notes.push_back({w.song.nextId++,2*measure,PPQ,36,96});
    });
    const auto withHidden=w.clip();
    drag(a,edge(),at(measure));
    drag(a,edge(),at(ClipTicks));
    CHECK(w.clip()==withHidden && p.source==ClipTicks);
    drag(a,edge(),at(measure));
    auto moveTo=[&](int tick,Qt::KeyboardModifiers modifiers){
        const auto pos=at(tick);
        QMouseEvent motion(QEvent::MouseMove,pos,a->mapToGlobal(pos),
                           Qt::NoButton,Qt::LeftButton,modifiers);
        QApplication::sendEvent(a,&motion);
    };
    // A changed modifier may arrive in the last move OR on release only.
    for(bool lastMove:{true,false}){
        sendMouse(a,edge(),QEvent::MouseButtonPress);
        moveTo(ClipTicks,Qt::ShiftModifier);
        CHECK(a->block && a->block->draft.source==measure && p==cut);
        moveTo(measure,Qt::ShiftModifier);
        CHECK(a->block && a->block->draft==cut && p==cut);
        moveTo(ClipTicks,Qt::ShiftModifier);
        CHECK(a->block && a->block->draft.source==measure && p==cut);
        if(lastMove){
            moveTo(ClipTicks,Qt::NoModifier);
            CHECK(a->block && a->block->draft.source==ClipTicks && p==cut);
        }
        sendMouse(a,at(ClipTicks),QEvent::MouseButtonRelease);
        CHECK(!a->block && p.source==ClipTicks && p.length==ClipTicks && w.clip()==withHidden);
        int hidden=0;
        forEachPlacedNote(w.song,0,[&](const Note& n,int,int){if(n.id==withHidden.notes.back().id)++hidden;});
        CHECK(hidden==1);
        w.undo();CHECK(p==cut && w.clip()==withHidden);
    }
    drag(a,edge(),at(ClipTicks),Qt::ShiftModifier);
    CHECK(w.clip()==withHidden && p.source==measure);
    sendMouse(a,at(PPQ),QEvent::MouseButtonDblClick);workflow::pump();
    sendMouse(r,{r->gridRect().right()-3,9},QEvent::MouseButtonDblClick);
    tap(r,{r->gridRect().right(),9},Qt::RightButton);
    CHECK(p.source==ClipTicks && w.clip()==withHidden);
    w.newProject();refocus(w);
    return 0;
}
int liveThumbnail(Window& w,const QString& dir,int passes){
    using workflow::pump;
    auto session=Song::blank();
    CHECK(session.activate(0));
    auto& track=session.tracks[0];
    track.placements[0]={measure,passes*measure};
    for(int tick:{Step,5*Step,10*Step})track.clips[0].notes.push_back({session.nextId++,tick,2*Step,36,90});
    track.clips[1].notes.push_back({session.nextId++,Step,2*Step,38,100});
    w.load(std::move(session));refocus(w);
    auto* a=w.arrange;
    auto* r=w.roll;
    sendMouse(a,{a->xAt(PPQ),a->cell(0,0).center().y()},QEvent::MouseButtonDblClick);pump();
    CHECK(r->isVisible() && !a->isVisible());
    auto* choice=w.viewMenu->findChild<QAction*>("splitPiano");
    CHECK(choice && choice->isCheckable() && !choice->isChecked());
    auto split=[&]{
        w.viewMenu->popup(w.mapToGlobal(QPoint(20,20)));pump();
        w.viewMenu->setActiveAction(choice);key(*w.viewMenu,Qt::Key_Return);
        w.activateWindow();r->setFocus();pump();
    };
    split();CHECK(choice->isChecked());
    CHECK(a->isVisible() && r->isVisible());
    const auto original=w.song;
    const auto note=[&](int i){return r->noteRect(w.clip().notes[i]).center();};
    auto passesImage=[&]{
        std::vector<QImage> images;
        for(int i=0;i<passes;++i){
            const auto body=a->cell(0,0);
            const int x=a->xAt(i*measure);
            images.push_back(a->grab({x,body.y(),a->xAt((i+1)*measure)-x,body.height()}).toImage());
        }
        return images;
    };
    const auto before=passesImage();
    const auto other=a->grab(a->cell(0,1)).toImage();
    // A grab by itself forces painting; also prove an update actually
    // arrives without a grab, a timer, playback or releasing the pointer.
    struct Watch final : QObject {
        int paints=0;
        bool eventFilter(QObject*,QEvent* e) override{
            if(e->type()==QEvent::Paint)++paints;
            return false;
        }
    } watch;
    a->installEventFilter(&watch);
    sendMouse(r,note(0),QEvent::MouseButtonPress,Qt::RightButton);pump();
    CHECK(watch.paints>0);
    CHECK(r->drag && r->drag->draft.notes.size()==2 && w.song==original);
    const auto partial=passesImage();
    CHECK(w.grab().save(dir+QString("/Erase-mid-stroke-%1.png").arg(passes)));
    for(int i=0;i<passes;++i)CHECK(before[i]!=partial[i]);
    sendMouse(r,note(1),QEvent::MouseMove,Qt::RightButton);pump();
    CHECK(r->drag && r->drag->draft.notes.size()==1 && w.song==original);
    const auto remaining=passesImage();
    for(int i=0;i<passes;++i)CHECK(partial[i]!=remaining[i]);
    CHECK(other==a->grab(a->cell(0,1)).toImage());
    key(*r,Qt::Key_Escape);
    sendMouse(r,note(1),QEvent::MouseButtonRelease,Qt::RightButton);pump();
    CHECK(!r->drag && w.song==original && passesImage()==before && !w.history.canUndo());
    key(*r,Qt::Key_E);
    watch.paints=0;
    sendMouse(r,note(0),QEvent::MouseButtonPress);
    for(int i=1;i<=64;++i)sendMouse(r,note(0)+(note(1)-note(0))*i/64,QEvent::MouseMove);
    CHECK(watch.paints==0);
    pump();CHECK(watch.paints>0 && watch.paints<64);
    CHECK(w.song==original && passesImage()==remaining);
    sendMouse(r,note(1),QEvent::MouseButtonRelease);pump();
    CHECK(!r->drag && w.clip().notes.size()==1 && passesImage()==remaining);
    key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(w.song==original && passesImage()==before && !w.history.canUndo());
    key(*r,Qt::Key_B);
    key(w,Qt::Key_F6);CHECK(a->isVisible() && !r->isVisible());
    key(w,Qt::Key_F7);CHECK(a->isVisible() && r->isVisible());
    if(passes==4){
        const auto initial=w.prefs;
        auto touch=initial;touch.touch=true;
        w.applyPreferences(touch);w.resize(820,512);pump();
        CHECK(a->isVisible() && r->isVisible() && a->bottom()-a->head()>=a->lineHeight());
        // A bank can fit its parent while its child keys overlap. Check
        // controls themselves, immediately after changing density and once
        // nested layout requests have settled, not just the outer shell.
        auto accessible=[&](QWidget* bar){
            for(auto* child:bar->findChildren<QWidget*>()){
                if(!child->isVisible() || (!dynamic_cast<Button*>(child) &&
                                          !qobject_cast<QComboBox*>(child)))continue;
                const auto bounds=QRect(child->mapTo(bar,QPoint()),child->size());
                if(!bar->rect().contains(bounds) || !child->parentWidget()->rect().contains(child->geometry())
                        || bar->childAt(bounds.center())!=child){
                    std::fprintf(stderr,"Bad hitbox: %s (%s) at %d,%d %dx%d in %s %dx%d on rail %dx%d\n",
                        qPrintable(child->objectName()),qPrintable(child->accessibleName()),
                        bounds.x(),bounds.y(),bounds.width(),bounds.height(),
                        qPrintable(child->parentWidget()->objectName()),
                        child->parentWidget()->width(),child->parentWidget()->height(),
                        bar->width(),bar->height());
                    return false;
                }
            }
            return true;
        };
        auto checkBanks=[&]{return accessible(w.transport->parentWidget()) && accessible(w.tools->parentWidget());};
        const bool firstFrame=checkBanks();
        if(!firstFrame)w.grab().save(dir+"/Touch-first.png");
        for(int i=0;i<5;++i)pump();
        CHECK(checkBanks());
        CHECK(w.grab().save(dir+"/Erase-touch-820.png"));
        CHECK(firstFrame);
        w.applyPreferences(initial);w.resize(1440,900);pump();
    }
    split();CHECK(!choice->isChecked() && r->isVisible() && !a->isVisible());
    key(w,Qt::Key_F7);
    w.newProject();refocus(w);
    return 0;
}
} // namespace
int timelineSmoke(const QString& dir){
    using namespace workflow;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto folder=tmp.filePath("Studio");CHECK(QDir().mkpath(folder));
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),folder);
    auto& w=*owner;auto* a=w.arrange;auto* r=w.roll;
    w.resize(1440,900);w.show();refocus(w);
    CHECK(!trimmedRepeat(w,dir));
    CHECK(!liveThumbnail(w,dir,1));
    CHECK(!liveThumbnail(w,dir,4));
    CHECK(w.song.trackCount()==0 && a->isVisible() && a->horizontal->isVisible());
    CHECK(w.song.minimumTicks==0 && w.song.bpm==120);
    const auto row=[&]{return a->band(a->rowFor(0)).center().y();};
    const auto at=[&](int t){return QPoint(a->xAt(t),row());};
    auto openAt=[&](int t){
        if(!a->isVisible())return false;
        sendMouse(a,at(t),QEvent::MouseButtonDblClick);pump();
        return r->isVisible() && !a->isVisible() && w.track==0;
    };
    auto note=[&](int i,int pitch){tap(r,r->noteRect({0,i*Step,Step,pitch,0}).center());};
    CHECK(workflow::legacySource(w,"lead") && openAt(0));
    note(0,60);note(2,63);note(8,67);note(12,65);
    CHECK(w.clip().notes.size()==4 && w.song.endTick()==ClipTicks);
    key(w,Qt::Key_F7);CHECK(a->isVisible());
    CHECK(adjust(w,at(PPQ),"repeatPattern",32));
    const auto& tr=w.song.tracks[0];
    CHECK(tr.start(0)==0 && tr.end(0)==32*measure && tr.placements[0].source==ClipTicks);
    CHECK(a->page.first<=32*measure-1 && a->page.end()>=32*measure);
    CHECK(navigate(w,129) && w.song.endTick()==32*measure);
    CHECK(openAt(start(129)+PPQ) && w.slot==1 && r->passage().origin==start(129));
    note(0,60);note(2,63);note(4,67);note(6,70);note(12,68);note(16,65);note(20,63);note(24,60);
    CHECK(w.clip().notes.size()==8 && w.song.endTick()==132*measure);
    key(w,Qt::Key_F7);CHECK(a->isVisible());
    const auto savedA=tr.placements[0];
    CHECK(!w.duplicateAction->isEnabled()); // both occupied: never overwrite the other source
    const auto preTrim=tr.placements[1];
    drag(a,{a->cell(0,1).right()-1,row()},at(start(130)));
    CHECK(tr.end(1)==start(130) && tr.placements[1].source==ClipTicks);
    drag(a,{a->cell(0,1).right()-1,row()},at(start(133)));
    CHECK(tr.placements[1]==preTrim && w.clip().notes.size()==8);
    const auto savedB=tr.placements[1];
    const auto chords=tr.clips;
    drag(a,at(start(129)+PPQ),at(start(131)+PPQ));
    CHECK(tr.start(1)==start(131) && w.song.endTick()==134*measure && tr.clips==chords);
    w.undo();CHECK(tr.placements[1]==savedB);
    sendMouse(a,at(start(129)+PPQ),QEvent::MouseButtonPress);
    sendMouse(a,at(start(130)+PPQ),QEvent::MouseMove);key(*a,Qt::Key_Escape);
    sendMouse(a,at(start(130)+PPQ),QEvent::MouseButtonRelease);
    CHECK(!a->block && tr.placements[1]==savedB);
    CHECK(adjust(w,at(start(129)+PPQ),"movePattern",28));
    CHECK(tr.placements[1]==savedB && tr.placements[0]==savedA);
    CHECK(adjust(w,at(start(129)+PPQ),"movePattern",193));
    CHECK(tr.start(1)==start(193) && w.song.endTick()==196*measure);
    CHECK(adjust(w,at(start(193)+PPQ),"movePattern",129));
    CHECK(tr.placements[1]==savedB && tr.clips==chords);
    CHECK(navigate(w,129));
    auto edge=a->cell(0,1).right()-1;
    drag(a,{edge,row()},at(start(135)));
    CHECK(tr.end(1)==start(135) && tr.placements[1].source==ClipTicks && w.song.endTick()==134*measure);
    CHECK(openAt(start(134)) && r->passage().origin==start(133) && r->passage().index==2);
    key(w,Qt::Key_F7);
    auto ruler=[&](int t){return QPoint(a->xAt(t),a->head()-8);};
    drag(a,ruler(start(129)),ruler(start(131)));
    CHECK((w.song.cycle==Cycle{start(129),start(131)}) && w.sound.looping() && w.tick()==start(129));
    int id=w.placeAutomation({Param::Gain,1},0,start(129),start(137));
    CHECK(id && w.song.endTick()==136*measure);
    auto* gain=w.song.clipById(id);CHECK(gain && gain->keys.size()>=2);
    w.edit([&]{for(auto& clip:w.song.automation)if(clip.id==id){
        clip.keys.front().value=70;clip.keys.back().value=34;
    }});
    CHECK(w.song.cycle.end==start(131) && tr.clips==chords && tr.placements[0]==savedA);
    CHECK(navigate(w,129));
    CHECK(w.grab().save(dir+"/Long-arrangement.png"));
    const int anchor=start(131),pixel=a->xAt(anchor);
    wheel(w,anchor,120,Qt::ControlModifier);
    CHECK(a->page.length==ClipTicks && std::abs(a->xAt(anchor)-pixel)<4);
    const int viewed=a->page.first;
    wheel(w,anchor,-120,Qt::ShiftModifier);
    CHECK(a->page.first>viewed && w.tick()==start(129));
    key(w,Qt::Key_0,Qt::ControlModifier);
    CHECK(a->page.first==0 && a->page.end()==136*measure);
    CHECK(w.grab().save(dir+"/Song-overview.png"));
    const auto original=std::make_unique<Song>(w.song);
    const auto path=dir+"/Long.ayaori";CHECK(w.saveAs(path));
    w.newProject();CHECK(w.song.trackCount()==0 && a->page.first==0 && a->page.length==SongTicks);
    w.openFile(path);refocus(w);
    CHECK(w.song==*original && w.song.endTick()==136*measure && w.sound.looping());
    CHECK(navigate(w,129));
    CHECK(bounce(w,tmp.filePath("loop.wav"),false,3));
    CHECK(!compareLoop(w.song,tmp.filePath("loop.wav"),Rate));
    CHECK(!compareLoop(w.song,tmp.filePath("loop44.wav"),44100));
    CHECK(bounce(w,tmp.filePath("bars.wav"),false,2,129,130,dir+"/Range.png"));
    QFile loop(tmp.filePath("loop.wav")),bars(tmp.filePath("bars.wav"));
    CHECK(loop.open(QFile::ReadOnly) && bars.open(QFile::ReadOnly) && loop.readAll()==bars.readAll());
    CHECK(bounce(w,tmp.filePath("section.mid"),true,2,129,130));
    CHECK(bounce(w,tmp.filePath("long.mid"),true,0));
    CHECK(QFileInfo(tmp.filePath("long.mid")).size()>QFileInfo(tmp.filePath("section.mid")).size());
    CHECK(bounce(w,tmp.filePath("long.wav"),false,0));
    QFile file(tmp.filePath("long.wav"));
    CHECK(file.open(QFile::ReadOnly) && file.size()==44LL+136*2*Rate*4);
    auto header=file.read(44);
    CHECK(header.left(4)=="RIFF" && qFromLittleEndian<quint32>(header.constData()+40)==136*2*Rate*4);
    CHECK(file.seek(44LL+128*2*Rate*4));loop.seek(44);
    CHECK(file.read(4*Rate*4)==loop.read(4*Rate*4));
    w.resize(820,520);pump();
    CHECK(navigate(w,513) && w.song==*original);
    CHECK(w.grab().save(dir+"/Compact-future.png"));
    w.seek(start(2048));pump();CHECK(w.tick()==start(2048) && w.song.endTick()==136*measure);
    CHECK(w.time->text().startsWith("2048.") && w.time->width()>=w.time->sizeHint().width());
    CHECK(w.grab().save(dir+"/Limit-2048.png"));
    w.newProject();
    auto minimum=[&](int bars){
        bool ok=false;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* value=dialog->findChild<QSpinBox*>("minimumBars");
            if(value){
                value->setValue(bars);ok=value->value()==bars;
                dialog->accept();
            }else dialog->reject();
        });
        w.signature(0);refocus(w);return ok;
    };
    CHECK(minimum(2048) && w.song.minimumTicks==MaxSongTicks && w.song.endTick()==MaxSongTicks);
    key(w,Qt::Key_0,Qt::ControlModifier);CHECK(a->page.length==MaxSongTicks);
    int marks=0;
    eachGridMark(w.song.meter,0,MaxSongTicks,a->span(),[&](int tick,const Signature&,int){
        if(tick%measure)marks+=100000;
        ++marks;
    });
    CHECK(marks>0 && marks<=1+a->span()/7);
    CHECK(minimum(0) && !w.song.minimumTicks);
    w.edit([&]{w.song.meter.set({start(129),3,4});});
    CHECK(inputBar(w,137,[&]{key(w,Qt::Key_G,Qt::ControlModifier);}));
    CHECK(w.tick()==start(129)+24*PPQ && w.song.meter.position(w.tick()).bar==137);
    CHECK(w.song.endTick()==SongTicks);
    w.newProject();
    CHECK(workflow::legacySource(w,"lead") && navigate(w,129) && openAt(start(129)+PPQ));
    note(0,60);CHECK(w.clip().notes.size()==1);
    // Duplicate a remote clip adjacent to itself, never at the old 5th bar.
    key(w,Qt::Key_D,Qt::ControlModifier);
    CHECK(w.slot==1 && tr.start(1)==start(133) && tr.end(1)==start(137));
    auto twice=std::make_unique<Song>(w.song);key(w,Qt::Key_D,Qt::ControlModifier);
    CHECK(w.song==*twice && !w.duplicateAction->isEnabled());
    w.undo();CHECK(tr.clips[1].notes.empty() && tr.clips[0].notes.size()==1);
    // A project containing only late material should open on that material.
    auto late=std::make_unique<Song>(w.song);w.load(*late);refocus(w);
    CHECK(a->page.first<=start(129) && a->page.end()>start(129) && w.tick()==0);
    CHECK(adjust(w,at(start(129)+PPQ),"movePattern",6));
    CHECK(navigate(w,1) && openAt(start(5)+PPQ) && w.slot==1);
    note(0,67);CHECK(w.clip().notes.size()==1 && tr.end(1)<=tr.start(0));
    CHECK(w.song.valid() && tr.clips[0]==late->tracks[0].clips[0]);
    w.newProject();
    std::puts("New -> Repeat 32 -> Go 129 -> B -> Move 193 + cancel + trim -> automation 136 -> loop -> reopen -> range and song WAV + MIDI");
    return 0;
}
}
