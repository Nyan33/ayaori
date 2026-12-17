// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "../project_assets.hpp"
#include "legacy_fixture.hpp"
#include "browser.hpp"
#include "ay_host.hpp"
#include <QPlainTextEdit>
#include "catalog_view.hpp"
#include "export.hpp"
#include "smoke_input.hpp"
#include <QDrag>
#include <QElapsedTimer>
#include <QMimeData>
#include <QTabBar>
#include <QWindow>
#include <QDialog>
#include <QDialogButtonBox>
#include <QMenu>
#include <QMessageBox>
#include <QListView>
#include <QPushButton>
#include <QInputDialog>
#include <QTemporaryDir>
#include <QToolTip>
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace ui {
namespace {
bool matchingKeys(Arrangement* a){
    const auto plus=a->addTrack->geometry(),curve=a->addCurve->geometry(),view=a->viewKey->geometry();
    const QRect header(0,0,a->left(),a->head());
    const auto select=a->selectClips->geometry();
    // Four independent targets, including the visible box-select tool.
    const int inset=std::min(12,(header.width()-4*plus.width()-12)/2);
    return plus.size()==curve.size() && view.size()==plus.size() && plus.width()==plus.height() &&
           plus.top()==curve.top() && plus.top()==view.top() &&
           plus.left()==inset && view.right()==header.right()-inset &&
           plus.right()+4<curve.left() && curve.right()+4<select.left() && select.right()+4<view.left() &&
           select.size()==plus.size() && a->childAt(select.center())==a->selectClips &&
           header.contains(plus) && header.contains(curve) && header.contains(view) &&
           a->childAt(view.center())==a->viewKey &&
           a->childAt(plus.center())==a->addTrack && a->childAt(curve.center())==a->addCurve &&
           a->addTrack->text().isEmpty() && a->addTrack->accessibleName()=="Add instrument track" &&
           (a->addTrack->isEnabled()?a->addTrack->toolTip().contains("Ctrl+Shift+T"):
                                     a->addTrack->toolTip().contains("in use"));
}
int trackWorkflow(Window& w,const QString& dir){
    // The true first-use picker and ABI2 drop are exercised elsewhere.
    // These legacy voices cover old song edits and all sixteen slots.
    auto* a=w.arrange;
    auto pump=[&]{
        QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        w.activateWindow();w.setFocus();QApplication::processEvents();
    };
    auto add=[&](QString key){return workflow::legacySource(w,key);};
    auto action=[&](int t,QString name){
        bool hit=false;
        QTimer::singleShot(0,&w,[&,name]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!menu)return;
            for(auto* item:menu->actions())if(item->objectName()==name){
                if(name=="renameTrack")QTimer::singleShot(0,&w,[]{
                    if(auto* edit=qobject_cast<QInputDialog*>(QApplication::activeModalWidget())){
                        edit->setTextValue("Understory");edit->accept();
                    }
                });
                hit=true;item->trigger();break;
            }
            menu->close();
        });
        tap(a,{21,a->cell(t,0).center().y()},Qt::RightButton);pump();
        return hit;
    };
    CHECK(add("lead") && w.song.trackCount()==1 && w.track==0 && w.song.tracks[0].source(0)==2);
    CHECK(w.mode==View::Arrange && !w.roll->isVisible());
    CHECK(w.grab().save(dir+"/playlist-first-track.png"));
    auto emptySlot=a->cell(0,0);
    const auto focused=a->grab(emptySlot).toImage();
    tap(a,a->cell(0,1).center());
    CHECK(w.slot==1 && a->grab(emptySlot).toImage()!=focused);
    w.undo();CHECK(w.song.trackCount()==0 && a->rows.empty());
    w.undo(true);CHECK(w.song.trackCount()==1 && w.trackTitle(0)=="Lead");
    CHECK(action(0,"renameTrack") && w.trackTitle(0)=="Understory");
    const auto first=w.song.tracks[0];
    for(int t=1;t<devices::Master;++t){
        CHECK(add("bass") && w.track==t && w.slot==0 && w.song.trackCount()==t+1);
        CHECK(w.song.tracks[t].source(t)==1 && w.song.tracks[0]==first);
        CHECK(w.trackTitle(t)==(t==1?"Bass":"Bass "+QString::number(t)));
        CHECK(a->cell(t,0).bottom()<a->height() && a->cell(t,0).top()>=a->head());
    }
    const int last=devices::Master-1;
    CHECK(w.freeTrack()==-1 && !a->addTrack->isEnabled() && a->scroll->value()>0);
    sendMouse(a,a->cell(last,0).center(),QEvent::MouseButtonDblClick);
    CHECK(w.mode==View::Piano && w.track==last && w.clip().notes.empty());
    const int pitch=w.roll->bases[last]+8;
    tap(w.roll,w.roll->noteRect({0,0,Step,pitch,96}).center());
    CHECK(w.clip().notes.size()==1 && w.clip().notes.front().pitch==pitch);
    {
        auto playback=compile(w.song);
        CHECK(playback.tones.size()==1 && playback.tones.front().track==last);
        std::array<float,4096> pcm{};
        render(playback,0,2048,pcm.data());
        CHECK(std::any_of(pcm.begin(),pcm.end(),[](float s){return std::abs(s)>0.0001f;}));
    }
    w.changeView(View::Arrange);a->reveal(last);pump();
    CHECK(w.grab().save(dir+"/playlist-last-track.png"));
    auto before=std::make_unique<Song>(w.song);
    const Target volume{Param::Gain,1};
    const int curve=w.placeAutomation(volume,0,0,PPQ*4);
    CHECK(curve);
    // Keep a drag still at the edge for multiple UI pulses. The first
    // and last instrument cannot be on screen at once at this height.
    auto across=[&](int direction){
        const auto box=a->automationRect(curve);
        QPoint grab(box.center().x(),box.top()+7);
        QPoint edge(grab.x(),direction>0?a->height()-3:a->head()+2);
        sendMouse(a,grab,QEvent::MouseButtonPress);
        sendMouse(a,edge,QEvent::MouseMove);
        int start=a->scroll->value();
        for(int i=0;i<180;++i)
            if(!QMetaObject::invokeMethod(&w.pulse,"timeout",Qt::DirectConnection))return false;
        int stop=a->scroll->value();
        sendMouse(a,edge,QEvent::MouseButtonRelease);
        return (stop-start)*direction>0 && !a->curve;
    };
    CHECK(across(1));
    CHECK(w.song.clipById(curve)->lane==last && w.song.clipById(curve)->target==volume);
    CHECK(across(-1));
    CHECK(w.song.clipById(curve)->lane==0 && w.song.clipById(curve)->first==0);
    w.undo();w.undo();w.undo();
    CHECK(w.song==*before);
    a->reveal(last);
    const auto ticket=w.libraryTicket[last];
    CHECK(action(last,"removeTrack"));
    CHECK(w.song.trackCount()==last && w.freeTrack()==last && w.libraryTicket[last]>ticket);
    CHECK(a->addTrack->isEnabled() && w.song.tracks[0]==first);
    w.undo();CHECK(w.song==*before);
    w.undo(true);CHECK(add("drums") && w.track==last && w.song.tracks[last].source(last)==0);
    CHECK(w.clip().notes.empty() && w.song.tracks[0]==first);
    w.edit([&]{w.song.scaleRoot=0;w.song.scaleMode=2;w.song.scaleSnap=true;});
    sendMouse(a,a->cell(last,0).center(),QEvent::MouseButtonDblClick);pump();
    CHECK(w.mode==View::Piano && !w.scaleSnap->isEnabled() && !w.scaleSnap->isChecked());
    CHECK(!w.scaleSnap->isVisible() && !w.scaleMode->isVisible() && !w.scaleRoot->isVisible());
    tap(w.roll,w.roll->noteRect({0,2*Step,Step,42,96}).center());
    CHECK(w.clip().notes.size()==1 && w.clip().notes.front().pitch==42); // Mapped F-sharp hat under C minor.
    w.newProject();pump();
    return 0;
}
}
int playlistDropSmoke(const QString& dir){
    // Qt's offscreen plugin rejects exec() without ever sending DragEnter.
    // The minimal plugin runs a genuine in-process platform drag loop. Never
    // inject pointer events into a desktop session or silently pass a no-op.
    if(QGuiApplication::platformName()!="minimal"){
        std::fprintf(stderr,"Playlist drop requires QT_QPA_PLATFORM=minimal:enable_fonts\n");
        return 77;
    }
    QTemporaryDir root;
    CHECK(root.isValid() && !dir.isEmpty() && QDir().mkpath(dir));
    const auto library=root.filePath("Studio");
    CHECK(QDir().mkpath(library));
    auto wav=compile(demo());wav.frames=Rate/4;
    writeWav(wav,pathOf(library+"/Kick.wav"));
    writeWav(wav,pathOf(library+"/Bass.wav"));
    writeWav(wav,pathOf(library+"/Drums.wav"));
    const auto args=QCoreApplication::arguments();
    CHECK(args.size()==6 && args[4]=="org.ayaori.probe" && args[5].size()==64);
    const auto probe=native::inspect(args[3],args[4],args[5]);
    auto session=std::make_unique<Window>(true,root.filePath("prefs.json"),library);
    auto& w=*session;
    w.resize(1240,760);w.show();w.activateWindow();QApplication::processEvents();
    auto* a=w.arrange;
    auto* browser=w.browser;
    auto* tabs=browser->findChild<QTabBar*>("browserPages");
    auto* list=browser->catalog->findChild<QListView*>("catalogResults");
    CHECK(tabs && list && list->dragEnabled() && browser->view->dragEnabled() && a->acceptDrops());
    tabs->setCurrentIndex(1);QApplication::processEvents();
    CHECK(!list->model()->rowCount() && a->rows.empty() && matchingKeys(a));
    auto prefs=w.prefs;
    CHECK(prefs.folders.add(Source::Plugins,probe.path)==FolderResult::Added);
    CHECK(prefs.folders.add(Source::Samples,library)==FolderResult::Added);
    w.applyPreferences(prefs);
    const auto wait=[&](auto condition){
        QElapsedTimer timer;timer.start();
        while(!condition()&&timer.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
        return condition();
    };
    CHECK(wait([&]{return !w.library->scanning();}) && list->isVisible() && list->model()->rowCount()==1);
    auto trust=[&](bool approve){
        if(QApplication::activeModalWidget())return false;
        auto* review=w.findChild<QAction*>("reviewAyInstall");
        if(!review)return false;
        review->trigger();workflow::pump();
        auto* dialog=w.findChild<QDialog*>("ayTrust");
        if(!dialog || !dialog->isVisible() || dialog->isModal())return false;
        auto* info=dialog->findChild<QPlainTextEdit*>("ayPins");
        if(!info || !info->toPlainText().contains(probe.pin) ||
           !info->toPlainText().contains(QDir::toNativeSeparators(probe.path)))return false;
        if(!approve)dialog->reject();else dialog->findChild<QPushButton*>("approveAyBuild")->click();
        workflow::pump();w.activateWindow();w.setFocus();workflow::pump();
        return true;
    };
    auto catalog=[&](QString key)->QMimeData*{
        for(int i=0;i<list->model()->rowCount();++i){
            const auto idx=list->model()->index(i,0);
            if(idx.data().toString()!=key)continue;
            list->setCurrentIndex(idx);
            return list->model()->mimeData({idx});
        }
        return nullptr;
    };
    enum Finish { Release,Cancel,Leave,Reject,Rescan,Decline };
    auto dragTo=[&](QWidget* source,QMimeData* data,QPoint pos,int row,Finish finish=Release,QString shot={}){
        if(!data){std::fprintf(stderr,"No payload\n");return false;}
        auto* drag=new QDrag(source);
        drag->setMimeData(data);
        QObject lifetime;
        bool sent=false,matched=false;
        auto send=[&](QPoint point,bool release=false){
            auto* host=w.windowHandle();
            const auto g=a->mapToGlobal(point);
            QMouseEvent event(release?QEvent::MouseButtonRelease:QEvent::MouseMove,
                host->mapFromGlobal(g),g,release?Qt::LeftButton:Qt::NoButton,
                release?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(host,&event);
        };
        QTimer::singleShot(0,&lifetime,[&]{
            sent=true;
            const auto outside=a->mapFromGlobal(source->mapToGlobal(source->rect().center()));
            send(outside);send(pos+QPoint(1,0));send(pos);
            matched=a->dropRow==row;
            if(source==list && row>=0){
                auto* swap=w.browser->findChild<QPushButton*>("catalogReplace");
                auto* add=w.browser->findChild<QPushButton*>("catalogApply");
                matched=matched && swap && add && !swap->isVisible() && !add->isVisible();
            }
            if(!matched)std::fprintf(stderr,"Expected drop row %d, got %d at %d,%d, entry %d, source %s\n",
                                    row,a->dropRow,pos.x(),pos.y(),a->dropEntry,source->objectName().toUtf8().constData());
            if(!shot.isEmpty())matched=matched && w.grab().save(dir+"/"+shot+".png");
            if(finish==Leave){
                send(outside);matched=matched && a->dropRow<0;send(outside,true);
            }else if(finish==Rescan){
                w.library->scan(w.prefs.folders);
                send(pos);matched=matched && a->dropRow<0;send(pos,true);
            }else if(finish==Cancel){
                QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
                QApplication::sendEvent(w.windowHandle(),&esc);
            }else{
                if((finish==Release || finish==Decline) && row>=0 && row<int(a->rows.size())){
                    QTimer::singleShot(0,&lifetime,[&]{
                        auto* q=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                        matched=matched && q && q->objectName()=="confirmReplacement" &&
                            q->defaultButton()==q->button(QMessageBox::Cancel) && q->text().contains("Probe");
                        if(q)q->button(finish==Decline?QMessageBox::Cancel:QMessageBox::Yes)->click();
                    });
                }
                send(pos,true);
            }
        });
        QTimer::singleShot(2000,&lifetime,[]{QDrag::cancel();});
        const auto result=drag->exec(Qt::CopyAction);
        QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        QApplication::processEvents();
        bool passed=sent && matched && a->dropRow<0 && (result==Qt::CopyAction)==(finish==Release);
        if(!passed)std::fprintf(stderr,"Sent=%d matched=%d residual=%d action=%d finish=%d\n",
                                int(sent),int(matched),a->dropRow,int(result),int(finish));
        return passed;
    };
    const auto space=QPoint(a->xAt(PPQ*6),a->height()-16);
    CHECK(dragTo(list,catalog("Probe"),space,0,Cancel));
    CHECK(dragTo(list,catalog("Probe"),space,0,Leave));
    CHECK(dragTo(browser,catalog("Probe"),space,-1,Reject));
    CHECK(dragTo(list,catalog("Probe"),{space.x(),12},-1,Reject));
    CHECK(dragTo(list,catalog("Probe"),space,0,Rescan));
    QElapsedTimer rescan;rescan.start();
    while(w.library->scanning() && rescan.elapsed()<3000)QApplication::processEvents(QEventLoop::AllEvents,20);
    CHECK(!w.library->scanning() && w.song.trackCount()==0 && !w.history.canUndo());
    CHECK(dragTo(list,catalog("Probe"),space,0,Release));
    CHECK(trust(false) && !w.song.trackCount() && !w.history.canUndo());
    CHECK(dragTo(list,catalog("Probe"),space,0,Release,"drop-blank"));
    CHECK(trust(true) && wait([&]{return w.ay->ready(0);}) && w.song.tracks[0].ay.binding);
    CHECK(w.song.trackCount()==1 && w.track==0 && w.mixer->selectedBus()==0 && w.trackTitle(0)=="Probe");
    w.undo();CHECK(a->rows.empty());w.undo(true);
    w.edit([&]{
        int beat=0;
        for(int pitch:{60,63,67,70,72,70,67,63,58,62,65,68,67,65,62,60})
            w.clip().notes.push_back({w.song.nextId++,beat++*PPQ,3*Step,pitch,96});
    });
    const auto notes=w.clip().notes;
    tabs->setCurrentIndex(2);workflow::pump();CHECK(list->model()->rowCount()==3);
    CHECK(dragTo(list,catalog("Bass"),space,1,Release,"drop-next"));
    CHECK(wait([&]{return w.song.trackCount()==2;}));
    CHECK(w.song.trackCount()==2 && w.track==1 && w.mixer->selectedBus()==1 && w.trackTitle(1)=="Bass");
    CHECK(w.song.tracks[1].sample.region && w.song.tracks[1].sample.region->tick==PPQ*6);
    auto before=std::make_unique<Song>(w.song);
    CHECK(dragTo(list,catalog("Drums"),a->cell(0,0).center(),0,Decline));
    CHECK(w.song==*before && w.track==1 && w.mixer->selectedBus()==1);
    auto* swap=w.browser->findChild<QPushButton*>("catalogReplace");
    CHECK(swap && swap->isVisible() && swap->accessibleName()=="Replace · Bass");
    CHECK(dragTo(list,catalog("Drums"),a->cell(0,0).center(),0,Release,"drop-replace"));
    CHECK(wait([&]{return bool(w.song.tracks[0].sample.data);}));
    CHECK(w.song.trackCount()==2 && !w.song.tracks[0].ay.binding && w.song.tracks[0].clips[0].notes==notes);
    CHECK(w.song.tracks[0].sample.rootKey==60 && !w.song.tracks[0].sample.region);
    CHECK(w.song.tracks[1]==before->tracks[1] && w.mixer->selectedBus()==0);
    w.undo();CHECK(w.song==*before);
    const int curve=w.placeAutomation({Param::Gain,1},0,0,PPQ*4);
    CHECK(curve && dragTo(list,catalog("Bass"),a->automationRect(curve).center(),-1,Reject));
    w.undo();CHECK(w.song==*before);
    tabs->setCurrentIndex(0);QApplication::processEvents();
    auto* tree=browser->view;
    tree->setCurrentIndex(browser->filtered->mapFromSource(browser->fs->index(library+"/Kick.wav")));
    QElapsedTimer timeout;timeout.start();
    while(!browser->sample && timeout.elapsed()<3000)QApplication::processEvents(QEventLoop::AllEvents,20);
    CHECK(browser->sample && browser->selection.endsWith("Kick.wav"));
    auto sampleDrag=[&](unsigned sequence){
        auto* data=new QMimeData;
        data->setData("application/x-ayaori-sample",QByteArray::number(sequence));return data;
    };
    CHECK(dragTo(tree,sampleDrag(browser->sequence+1),space,-1,Reject));
    CHECK(dragTo(tree,sampleDrag(browser->sequence),space,2,Release,"drop-wave"));
    CHECK(w.song.trackCount()==3 && w.track==2 && w.mixer->selectedBus()==2 && w.trackTitle(2)=="Kick");
    CHECK(w.song.tracks[2].sample.data==browser->sample);
    // These two originals deliberately contain identical audio. The project
    // must keep each link so that moving just one never breaks the other.
    const auto bass=w.song.tracks[1].sample.data,kick=browser->sample;
    CHECK(bass && kick && *bass==*kick && bass!=kick);
    CHECK(!bass->source.sha256.empty() && bass->source.sha256==kick->source.sha256);
    CHECK(!bass->source.identity.empty() && !kick->source.identity.empty());
    CHECK(bass->source.identity!=kick->source.identity && !assets::sameSource(bass,kick));
    CHECK(bass->source.path.ends_with("Bass.wav") && kick->source.path.ends_with("Kick.wav"));
    CHECK(assets::recordings(w.song).size()==2);
    CHECK(w.song.tracks[2].sample.region && w.song.tracks[2].sample.region->tick==PPQ*6);
    w.undo();CHECK(w.song==*before);
    tabs->setCurrentIndex(1);QApplication::processEvents();
    w.edit([&]{for(int i=2;i<devices::Master;++i)w.activateTrack(i,"Kit");});
    w.resize(900,600);QApplication::processEvents();
    CHECK(matchingKeys(a) && !a->addTrack->isEnabled());
    w.edit([&]{w.song.removeTrack(3);});a->scroll->setValue(a->scroll->maximum());
    CHECK(a->band(int(a->rows.size())).bottom()<a->height());
    CHECK(dragTo(list,catalog("Probe"),{a->xAt(PPQ),a->height()-20},devices::Master-1,Release,"drop-narrow"));
    CHECK(!QApplication::activeModalWidget() && wait([&]{return w.ay->ready(3);}) && w.song.tracks[3].ay.binding);
    CHECK(w.song.trackCount()==devices::Master && w.track==3 && w.mixer->selectedBus()==3);
    CHECK(a->cell(3,0).top()>=a->head() && a->cell(3,0).bottom()<a->height());
    // At capacity even a tall screen has no legal insertion target.
    w.resize(1280,200+devices::Master*a->lineHeight());QApplication::processEvents();
    const auto spare=a->band(int(a->rows.size())).center();
    CHECK(a->rect().contains(spare));
    *before=w.song;
    CHECK(dragTo(list,catalog("Probe"),spare,-1,Reject) && w.song==*before);
    w.prefs.touch=true;w.applyDensity();w.resize(900,620);QApplication::processEvents();
    CHECK(matchingKeys(a) && a->addTrack->height()==44);
    return 0;
}
int playlistSmoke(Window& w,const QString& dir){
    QTemporaryDir tmp;CHECK(tmp.isValid());
    auto* a=w.arrange;
    auto pump=[&]{
        QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
        w.activateWindow();w.setFocus();QApplication::processEvents();
    };
    auto capture=[&](QString view){pump();return w.grab().save(dir+"/"+view+".png");};
    CHECK(w.mode==View::Arrange && a->isVisible() && a->rows.empty());
    CHECK(!w.rollBox->isVisible() && !w.history.canUndo());
    CHECK(matchingKeys(a));
    const auto keyRest=a->addTrack->grab().toImage();
    sendMouse(a->addTrack,a->addTrack->rect().center(),QEvent::MouseButtonPress);
    CHECK(a->addTrack->isDown() && keyRest!=a->addTrack->grab().toImage());
    sendMouse(a->addTrack,{-1,-1},QEvent::MouseButtonRelease);
    CHECK(!a->addTrack->isDown() && !QApplication::activeModalWidget());
    // Cancel via mouse, toolbar or keyboard; no ghost tracks or dirty project.
    auto blank=QPoint(a->xAt(PPQ),a->head()+a->lineHeight()/2);
    tap(a,blank);CHECK(!QApplication::activeModalWidget());
    // A fake row seam would appear both in the header and in the grid.
    const auto canvas=a->grab().toImage();
    const auto pixel=[&](int x,int y){return canvas.pixelColor(qRound(x*canvas.devicePixelRatio()),qRound(y*canvas.devicePixelRatio()));};
    for(int x:{25,a->xAt(PPQ/2)}){
        const int y=a->head()+a->lineHeight()-1;
        CHECK(pixel(x,y)==pixel(x,y-2) && pixel(x,y)==pixel(x,y+2));
    }
    for(int path=0;path<9;++path){
        if(!path)tap(a->addTrack,a->addTrack->rect().center());
        else if(path==1)key(w,Qt::Key_F7);
        else if(path==2)w.views[int(View::Piano)]->click();
        else if(path==3)tap(a,{12,blank.y()});
        else if(path==4)sendMouse(a,blank,QEvent::MouseButtonDblClick);
        else if(path==5)key(w,Qt::Key_T,Qt::ControlModifier|Qt::ShiftModifier);
        else if(path==8){
            CHECK(w.addMenu->title()=="&Add" && w.addMenu->actions().first()->text()=="Add &Plug-in…");
            w.addMenu->actions().first()->trigger();
        }
        else{
            a->addCurve->setFocus(Qt::TabFocusReason);
            key(*a->addCurve,Qt::Key_Backtab,Qt::ShiftModifier);
            CHECK(a->addTrack->hasFocus());
            key(*a->addTrack,path==6?Qt::Key_Space:Qt::Key_Return);
        }
        QApplication::processEvents();
        auto* picker=w.findChild<QDialog*>("instrumentCatalog");
        CHECK(picker && picker->isVisible());
        auto* items=picker->findChild<QListView*>("catalogResults");
        auto* guide=picker->findChild<QLabel*>("pluginGuide");
        CHECK(items && !items->model()->rowCount() && guide && guide->isVisible() && guide->openExternalLinks());
        if(path==8){
            CHECK(picker->grab().save(dir+"/empty-instrument-picker.png"));
            // Exercise the real link hitbox without sending the test system
            // to GitHub or starting a browser on the Windows runner.
            guide->setOpenExternalLinks(false);
            QString url;QObject guard;
            QObject::connect(guide,&QLabel::linkActivated,&guard,[&](QString target){url=target;});
            tap(guide,guide->rect().center());
            CHECK(url=="https://github.com/Nyan33/ayaori#external-instruments");
        }
        picker->reject();pump();
        CHECK(a->rows.empty() && !w.history.canUndo() && w.mode==View::Arrange);
        CHECK(w.views[int(View::Arrange)]->isChecked() && !w.views[int(View::Piano)]->isChecked());
    }
    auto* midi=w.addMenu->findChild<QAction*>("addMidiOut");
    CHECK(midi && midi->isEnabled());midi->trigger();pump();
    CHECK(w.song.trackCount()==1 && w.song.rack.instruments[0].midiPort==1 && w.trackTitle(0)=="MIDI Out");
    w.undo();CHECK(!w.song.trackCount() && !w.history.canUndo());
    CHECK(trackWorkflow(w,dir)==0);
    w.load(demo());pump();
    auto at=[&](int quarters,int y=29){return QPoint(a->xAt(quarters*PPQ),y);};
    tap(a,at(2));CHECK(w.tick()==2*PPQ && !w.history.canUndo());
    auto rim=a->cell(0,0);tap(a,{rim.right()-6,rim.center().y()});
    CHECK(!w.history.canUndo()); // Edge click must not shorten a pattern.
    // Press and release can be coalesced without any intermediate move.
    // An invisible full-song loop has no resize handles.
    sendMouse(a,at(0,3),QEvent::MouseButtonPress);
    sendMouse(a,at(2,3),QEvent::MouseButtonRelease);
    CHECK(w.song.cycle==Cycle{} && !w.history.canUndo() && w.tick()==2*PPQ);
    drag(a,at(0),at(2),Qt::ControlModifier);
    CHECK((w.song.cycle==Cycle{0,2*PPQ}));
    drag(a,at(4),{a->xAt(4*PPQ+2*Step),29},Qt::ControlModifier);
    CHECK((w.song.cycle==Cycle{4*PPQ,4*PPQ+2*Step}));
    drag(a,{a->xAt(4*PPQ+Step),3},{a->xAt(6*PPQ+Step),3});
    CHECK((w.song.cycle==Cycle{6*PPQ,6*PPQ+2*Step}));
    w.load(demo());pump();
    drag(a,at(12),at(4),Qt::ControlModifier);
    CHECK((w.song.cycle==Cycle{4*PPQ,12*PPQ}) && w.tick()==4*PPQ && w.sound.looping());
    CHECK(w.loop->isChecked());
    // Regression: a musician leaves a gray selection for editing/export, not
    // a playback loop. Exercise the button, save/open and ruler, not settings.
    const auto legacyPath=tmp.filePath("legacy-range.ayaori");
    CHECK(w.saveAs(legacyPath));
    int schema=0;CHECK(readSong(pathOf(legacyPath),&schema).loopEnabled() && schema<19);
    tap(w.loop,w.loop->rect().center());pump();
    CHECK(!w.sound.looping() && !w.loop->isChecked() && (w.song.cycle==Cycle{4*PPQ,12*PPQ}));
    const auto offPath=tmp.filePath("silent-range.ayaori");CHECK(w.saveAs(offPath));
    w.openFile(legacyPath);CHECK(w.sound.looping() && w.loop->isChecked());
    w.openFile(offPath);pump();
    CHECK(!w.sound.looping() && !w.loop->isChecked() && (w.song.cycle==Cycle{4*PPQ,12*PPQ}));
    CHECK(readSong(pathOf(offPath),&schema)==w.song && schema==19);
    tap(w.loop,w.loop->rect().center());pump();CHECK(w.sound.looping());
    w.undo();CHECK(!w.sound.looping() && !w.loop->isChecked());
    w.undo(true);CHECK(w.sound.looping() && w.loop->isChecked());
    w.load(demo());pump();CHECK(w.song.cycle==Cycle{} && !w.sound.looping());
    tap(w.loop,w.loop->rect().center());pump();
    const auto whole=tmp.filePath("whole-loop.ayaori");CHECK(w.saveAs(whole));
    w.openFile(whole);CHECK(w.song.cycle==Cycle{} && w.loop->isChecked() && w.sound.looping());
    w.openFile(legacyPath);pump();
    drag(a,at(8,4),at(12,4));CHECK((w.song.cycle==Cycle{8*PPQ,16*PPQ}));
    w.undo();CHECK((w.song.cycle==Cycle{4*PPQ,12*PPQ}));
    drag(a,at(4,4),at(3,4));CHECK((w.song.cycle==Cycle{3*PPQ,12*PPQ}));
    w.undo();drag(a,at(12,4),at(16,4));CHECK((w.song.cycle==Cycle{4*PPQ,16*PPQ}));
    w.undo();CHECK((w.song.cycle==Cycle{4*PPQ,12*PPQ}));
    tap(a,a->cell(1,0).center());CHECK(w.track==1);
    auto create=[&](Param param){
        QTimer::singleShot(0,&w,[&,param]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!menu)return;
            for(auto* action:menu->actions())if(action->objectName()=="createCurve"+QString::number(int(param))){
                action->trigger();break;
            }
            menu->close();
        });
        a->addCurve->click();pump();
    };
    create(Param::Gain);
    const Target gain{Param::Gain,2};
    auto* volume=w.song.find(gain);
    CHECK(volume && volume->first==4*PPQ && volume->end==12*PPQ && volume->lane==1);
    auto id=volume->id;
    const auto r=a->automationRect(id);
    CHECK(r.top()>a->cell(1,0).bottom() && r.bottom()<a->cell(2,0).top());
    const auto point=a->automationPoint(id,volume->keys.back());
    const auto body=at(8,r.top()+7);
    for(auto here:{point,body,at(23,r.center().y())}){
        sendMouse(a,here,QEvent::MouseMove,Qt::NoButton);
        CHECK(a->cursor().shape()==Qt::ArrowCursor);
    }
    const auto same=w.song;
    tap(a,point+QPoint(1,2));CHECK(w.song==same);
    sendMouse(a,body,QEvent::MouseButtonPress);
    sendMouse(a,at(9,body.y()),QEvent::MouseMove);
    CHECK(a->cursor().shape()==Qt::ClosedHandCursor);
    key(w,Qt::Key_Escape);
    sendMouse(a,at(9,body.y()),QEvent::MouseButtonRelease);
    CHECK(w.song==same && !a->curve && a->cursor().shape()==Qt::ArrowCursor);
    sendMouse(a,body,QEvent::MouseButtonPress);
    sendMouse(a,{body.x(),a->cell(2,0).center().y()},QEvent::MouseButtonRelease);
    CHECK(w.song.clipById(id)->lane==2 && w.song.clipById(id)->first==4*PPQ);
    w.undo();CHECK(w.song==same);volume=w.song.clipById(id);
    drag(a,a->automationPoint(id,volume->keys.back()),a->automationPoint(id,{12*PPQ,0,false}));
    CHECK(w.song.value(gain,12*PPQ)==0);
    tap(a,at(8,r.bottom()-9),Qt::RightButton);
    CHECK(w.song.clipById(id)->keys.size()==3 && w.song.clipById(id)->keys[1].tick==8*PPQ);
    w.undo();CHECK(w.song.clipById(id)->keys.size()==2);
    const auto before=w.song;
    auto start=QPoint(a->xAt(8*PPQ),r.top()+7);
    drag(a,start,QPoint(a->xAt(12*PPQ),a->cell(2,0).center().y()));
    auto* moved=w.song.clipById(id);
    CHECK(moved && moved->first==8*PPQ && moved->end==16*PPQ && moved->lane==2);
    CHECK(moved->target==gain && w.song.value(gain,16*PPQ)==0);
    CHECK(a->automationRect(id).top()>a->cell(2,0).bottom());
    w.undo();CHECK(w.song==before);w.undo(true);
    auto movedFrame=a->automationRect(id);
    drag(a,{movedFrame.right()-1,movedFrame.top()+6},at(20,movedFrame.top()+6));
    CHECK(w.song.clipById(id)->end==20*PPQ);
    // Duplicate target, disjoint range, no accidental edits to its neighbour.
    tap(a,at(24,movedFrame.center().y()));
    CHECK(w.song.automation.size()==2 && w.song.automation.back().first==24*PPQ);
    auto other=w.song.automation.back().id;
    CHECK(w.song.clipById(other)->target==gain);
    auto stable=w.song;
    drag(a,at(26,movedFrame.top()+6),at(18,movedFrame.top()+6));
    CHECK(w.song==stable);
    key(w,Qt::Key_Delete);CHECK(!w.song.clipById(other) && w.song.clipById(id));
    w.undo();CHECK(w.song==stable);
    create(Param::Tempo);CHECK(w.song.find(Tempo));
    auto tempoId=w.song.find(Tempo)->id;
    auto& tempo=*w.song.find(Tempo);
    drag(a,a->automationPoint(tempoId,tempo.keys.back()),a->automationPoint(tempoId,{tempo.end,168,false}));
    CHECK(std::abs(w.song.value(Tempo,12*PPQ)-168)<=2);
    auto tempoBox=a->automationRect(tempoId);
    tap(a,at(8,tempoBox.top()+25),Qt::RightButton);
    CHECK(w.song.clipById(tempoId)->keys.size()==3);
    CHECK(w.saveAs(tmp.filePath("playlist.ayaori")));
    const auto path=w.file;const auto expected=w.song;
    w.newProject();CHECK(w.song.automation.empty() && w.arrange->rows.empty() && w.song.cycle==Cycle{});
    w.openFile(path);CHECK(w.song==expected && a->isVisible() && !w.roll->isVisible());
    w.seek(7*PPQ);CHECK(capture("playlist-clips"));
    sendMouse(a,at(6),QEvent::MouseButtonDblClick);CHECK(w.song.cycle==Cycle{});
    CHECK(!w.history.canRedo());w.undo();CHECK(w.song==expected);
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano);
    key(w,Qt::Key_N,Qt::ControlModifier);CHECK(w.mode==View::Arrange && !w.roll->isVisible());
    CHECK(a->rows.empty() && !w.history.canUndo());
    return 0;
}
}
