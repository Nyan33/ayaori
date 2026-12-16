// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "browser.hpp"
#include "project_browser.hpp"
#include "smoke_input.hpp"
#include "audio_clip_view.hpp"
#include "vst_identity.hpp"
#include "../project_storage.hpp"
#include <QContextMenuEvent>
#include <QDialog>
#include <QDir>
#include <QDrag>
#include <QFile>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QWindow>
#include <filesystem>

namespace ui {
namespace {
using workflow::pump;
void clickRow(QListWidget* list,int row,Qt::KeyboardModifiers mods={}){
    const auto pt=list->visualItemRect(list->item(row)).center();
    auto* viewport=list->viewport();
    for(auto kind:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}){
        QMouseEvent click(kind,pt,viewport->mapToGlobal(pt),Qt::LeftButton,
            kind==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,mods);
        QApplication::sendEvent(viewport,&click);
    }
    pump();
}
QMenu* context(QListWidget* list,int row){
    const auto pt=list->visualItemRect(list->item(row)).center();
    auto* view=list->viewport();
    QContextMenuEvent e(QContextMenuEvent::Mouse,pt,view->mapToGlobal(pt));
    QApplication::sendEvent(view,&e);pump();
    return qobject_cast<QMenu*>(QApplication::activePopupWidget());
}
bool choose(QMenu* menu,const char* name){
    if(!menu)return false;
    auto* action=menu->findChild<QAction*>(name);
    if(!action || !action->isEnabled()){menu->close();return false;}
    action->trigger();menu->close();pump();return true;
}
}
int projectBrowserSmoke(const QString& dir){
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    auto owner=std::make_unique<Window>(true,tmp.filePath("author.json"),tmp.path());
    auto& w=*owner;w.resize(1440,900);w.show();w.activateWindow();pump();
    auto session=std::make_unique<Song>(Song::blank());
    for(int t:{0,1,2,3,4})CHECK(session->activate(t));
    session->tracks[1].name="Chords";session->tracks[2].name="Keys";
    auto& phrase=session->tracks[1].clips[0];
    phrase.notes.push_back({session->nextId++,0,PPQ,56,94});
    const auto source=phrase.id;
    CHECK(session->valid());w.load(*session);pump();
    auto* tabs=w.browser->findChild<QTabBar*>("browserPages");
    CHECK(tabs && tabs->count()==4 && tabs->isVisible());
    tap(tabs,tabs->tabRect(3).center());pump();
    auto* page=w.browser->project;
    CHECK(page->isVisible() && page->empty->isVisible());
    tap(page->kinds,page->kinds->tabRect(ProjectBrowser::Patterns).center());pump();
    auto* list=page->list;
    CHECK(list->count()==1 && page->items[0].id==source && page->items[0].uses==1);
    clickRow(list,0);
    CHECK(choose(context(list,0),"projectDuplicate"));
    CHECK(list->count()==2 && list->currentRow()==1 && page->items[1].uses==0);
    auto* menu=context(list,1);
    CHECK(menu && menu->findChild<QAction*>("projectOpen") && !menu->findChild<QAction*>("projectOpen")->isEnabled());
    CHECK(menu->grab().save(dir+"/unassigned-menu.png"));menu->close();pump();
    key(*list,Qt::Key_Return);CHECK(w.mode==View::Arrange);
    for(int i=0;i<2;++i)key(*list,Qt::Key_D,Qt::ControlModifier);
    CHECK(list->count()==4 && w.song.retainedPatterns.size()==3);
    clickRow(list,0);clickRow(list,2,Qt::ControlModifier);CHECK(list->selectedItems().size()==2);
    clickRow(list,1);clickRow(list,3,Qt::ShiftModifier);CHECK(list->selectedItems().size()==3);
    clickRow(list,0);
    CHECK(choose(context(list,0),"projectSelectUnused"));
    CHECK(list->selectedItems().size()==3 && !list->item(0)->isSelected());
    CHECK(w.grab().save(dir+"/select-unused.png"));

    auto* a=w.arrange;
    // Send through Qt's real drag loop. The minimal QPA backend exercises
    // the source identity, lane choice, drop handler and drag cleanup.
    const bool nativeDrag=QGuiApplication::platformName()=="minimal";
    auto drop=[&](int from,int track,int tick,bool cancel=false){
        w.activateWindow();pump();
        clickRow(list,from);
        if(!nativeDrag){
            // Offscreen has no native drag loop. Use the accessible action
            // that routes through the same placement and undo transaction.
            w.select(track,0);w.seek(tick+1);pump();
            return !cancel && choose(context(list,from),"projectPlace");
        }
        QObject lifetime;
        const int row=a->rowFor(track);
        if(row<0)return false;
        const auto pos=QPoint(a->xAt(tick),a->band(row).center().y());
        auto send=[&](QPoint point,bool release=false){
            auto* host=w.windowHandle();
            const auto g=a->mapToGlobal(point);
            QMouseEvent event(release?QEvent::MouseButtonRelease:QEvent::MouseMove,
                host->mapFromGlobal(g),g,release?Qt::LeftButton:Qt::NoButton,
                release?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(host,&event);
        };
        bool sent=false,matched=false;
        QTimer::singleShot(0,&lifetime,[&]{
            sent=true;
            const auto outside=a->mapFromGlobal(list->mapToGlobal(list->rect().center()));
            send(outside);send(pos+QPoint(1,0));send(pos);
            matched=a->dropRow==row;
            if(cancel)send(outside);
            send(cancel?outside:pos,true);
        });
        QTimer::singleShot(2000,&lifetime,[]{QDrag::cancel();});
        page->startDrag();
        QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);pump();
        return sent && matched && a->dropRow<0 && !page->dragging();
    };
    if(nativeDrag)CHECK(drop(0,2,PPQ,true) && w.song.tracks[2].clips[0].notes.empty());
    CHECK(drop(0,2,PPQ));
    CHECK(w.song.tracks[2].clips[0].sourceId()==source && w.song.tracks[2].start(0)==PPQ);
    CHECK(page->items[0].uses==2 && page->items[1].uses==0);
    const int independent=page->items[1].id;
    CHECK(drop(1,3,2*PPQ) && w.song.tracks[3].clips[0].sourceId()==independent);
    CHECK(w.grab().save(dir+"/linked-patterns.png"));
    clickRow(list,0);menu=context(list,0);CHECK(menu);
    auto* tracks=menu->findChild<QMenu*>("patternTrack");
    CHECK(tracks && tracks->actions().size()==2 && tracks->actions()[1]->text().contains("Keys"));
    tracks->actions()[1]->trigger();menu->close();pump();
    CHECK(w.mode==View::Piano && w.track==2 && w.slot==0);
    w.edit([&]{w.clip().notes[0].pitch=57;});pump();
    CHECK(w.song.tracks[1].clips[0].notes[0].pitch==57 && w.song.tracks[3].clips[0].notes[0].pitch==56);
    w.undo(false);CHECK(w.song.tracks[1].clips[0].notes[0].pitch==56 && w.clip().notes[0].pitch==56);
    w.undo(true);CHECK(w.song.tracks[1].clips[0].notes[0].pitch==57 && w.clip().notes[0].pitch==57);
    w.changeView(View::Arrange);pump();


    auto erase=[&](bool confirm,int expectedUses){
        QObject lifetime;
        bool shown=false;
        QTimer::singleShot(0,&lifetime,[&]{
            auto* dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if(!dialog)return;
            shown=dialog->objectName()=="confirmProjectDelete" &&
                dialog->defaultButton()==dialog->button(QMessageBox::Cancel) &&
                dialog->informativeText().contains(expectedUses?QString("removes %1 placement").arg(expectedUses):"No placements");
            dialog->button(confirm?QMessageBox::Yes:QMessageBox::Cancel)->click();
        });
        key(*list,Qt::Key_Delete);pump();
        return shown;
    };
    clickRow(list,0);
    CHECK(choose(context(list,0),"projectSelectUnused") && list->selectedItems().size()==2);
    CHECK(erase(false,0) && list->count()==4);
    CHECK(erase(true,0) && list->count()==2 && page->items[0].uses==2 && page->items[1].uses==1);
    clickRow(list,0);CHECK(erase(true,2) && list->count()==1 && page->items[0].id==independent);
    CHECK(w.song.tracks[1].clips[0].notes.empty() && w.song.tracks[2].clips[0].notes.empty());
    w.undo(false);CHECK(list->count()==2 && page->items[0].uses==2);
    int tempo=0;
    w.edit([&]{tempo=w.song.place(Tempo,0,4*PPQ,1);});
    CHECK(tempo && w.song.clipById(tempo));
    tap(page->kinds,page->kinds->tabRect(ProjectBrowser::Automation).center());pump();
    CHECK(list->count()==1 && page->items[0].uses && !page->items[0].placeable());
    w.removeAutomation(tempo);pump();
    CHECK(list->count()==1 && !page->items[0].uses && !w.song.clipById(tempo));
    CHECK(choose(context(list,0),"projectSelectUnused") && list->selectedItems().size()==1);
    CHECK(drop(0,1,PPQ) && w.song.clipById(tempo));
    CHECK(w.song.clipById(tempo)->first==PPQ && w.song.clipById(tempo)->end==5*PPQ);
    w.removeAutomation(tempo);clickRow(list,0);CHECK(erase(true,0) && !list->count());
    w.undo(false);CHECK(list->count()==1 && !page->items[0].uses);
    auto copy=std::make_shared<Sample>();
    copy->rate=48000;copy->channels=1;copy->pcm.resize(1024,23);
    w.edit([&]{
        auto& lane=w.song.tracks[4];
        lane.name="Tape";
        lane.sample={copy,60,8,965,AudioRegion{Step}};
        lane.sample.region->fades[0]={33,-4,true};
        w.song.tracks[0].sample=lane.sample.sampler();
    });
    tap(page->kinds,page->kinds->tabRect(ProjectBrowser::Audio).center());pump();
    CHECK(list->count()==1 && page->items[0].uses==2 && page->items[0].samplers==1);
    clickRow(list,0);
    menu=context(list,0);
    CHECK(menu && menu->findChild<QAction*>("projectDelete") && !menu->findChild<QAction*>("projectDelete")->isEnabled());
    menu->close();pump();
    CHECK(!erase(true,2) && list->count()==1 && page->items[0].uses==2);
    w.edit([&]{w.song.tracks[0].sample={};assets::detachAudio(w.song,4,0);});pump();
    CHECK(w.song.tracks[4].emptyAudio && w.song.retainedAudio.size()==1);
    CHECK(choose(context(list,0),"projectSelectUnused") && list->selectedItems().size()==1);
    CHECK(drop(0,4,PPQ) && w.song.retainedAudio.empty());
    auto& restored=w.song.tracks[4].sample;
    CHECK(restored.data==copy && restored.region && restored.region->tick==PPQ);
    CHECK(restored.region->fades[0].duration==33 && restored.region->fades[0].tension==-4);
    CHECK(choose(context(list,0),"projectSelectUnused") && list->selectedItems().isEmpty());
    CHECK(w.song.retainedAutomation.size()==1 && assets::patterns(w.song).size()==2);
    clickRow(list,0);CHECK(erase(true,1) && !list->count());
    w.undo(false);CHECK(list->count()==1 && w.song.tracks[4].sample.data==copy);


    // The following identifiers intentionally have no binary. The test
    // verifies missing-device handling, never plug-in execution or trust.
    const auto original=tmp.filePath("Lead take.wav");
    {
        auto plan=std::make_unique<Plan>(compile(demo(),Rate));
        plan->frames=Rate;writeWav(*plan,pathOf(original));
    }
    auto offline=std::make_unique<Song>(Song::blank());
    CHECK(offline->meter.set({0,3,4}));
    for(int t:{0,1,2})CHECK(offline->activate(t));
    offline->tracks[0].name="Lead take";offline->tracks[1].name="Brass";offline->tracks[2].name="Electric";
    auto& audio=offline->tracks[0].sample;
    audio={readSourceWav(pathOf(original)),60,101,Rate-47,AudioRegion{Step}};
    audio.region->repeats=3;audio.region->fades[0]={1600,12,true};
    auto vst=std::make_shared<VstBinding>();
    vst->classId=std::string(32,'a');vst->binarySha=std::string(64,'b');vst->state={1,2,3};
    auto fx=std::make_shared<VstBinding>(*vst);
    fx->classId=std::string(32,'c');fx->state={7,8};
    offline->tracks[1].external.binding=vst;
    offline->tracks[1].externalFx.source.binding=fx;
    auto ay=std::make_shared<AyBinding>();
    ay->id="test.ayaori.placeholder";ay->binarySha=std::string(64,'d');ay->state={3,4,5};
    offline->tracks[2].ay.binding=ay;
    CHECK(offline->valid());
    w.load(*offline);pump();
    CHECK(w.saveProjectFolder(tmp.path(),"Session",false,true));
    const auto project=w.file;
    const auto managed=storage::localFile(pathOf(project),audio.data->source.sha256,false);
    w.load(Song::blank());pump();
    const auto spare=tmp.filePath("Returned.wav");
    CHECK(std::filesystem::exists(managed));
    std::filesystem::rename(managed,pathOf(spare));
    CHECK(QFile::rename(original,original+".moved"));
    // A previous session approval must not hide a missing plug-in even if
    // the empty .vst3 bundle folder is still there or audio was cached.
    const auto emptyBundle=tmp.filePath("Gone.vst3");
    CHECK(QDir().mkpath(emptyBundle+"/Contents/Resources"));
    w.trustedVst.insert(approvalKey(*vst),emptyBundle);
    w.trustedVst.insert(approvalKey(*fx),tmp.filePath("Deleted.vst3"));
    for(auto* stale:{&w.vstSlots[1],&w.vstFxSlots[1]}){
        stale->audio=copy;stale->source=std::make_shared<Song>(*offline);stale->selectedBundle=emptyBundle;
    }
    w.openFile(project);pump();
    CHECK(!w.vstSlots[1].audio && !w.vstSlots[1].source && w.vstSlots[1].selectedBundle.isEmpty());
    CHECK(!w.vstFxSlots[1].audio && !w.vstFxSlots[1].source && w.vstFxSlots[1].selectedBundle.isEmpty());
    CHECK(w.file==project && w.song.tracks[0].sample.data && w.song.tracks[0].sample.data->source.missing);
    CHECK(w.song.tracks[0].sample.region==audio.region);
    CHECK(w.missingTrack(0) && w.missingTrack(1) && w.missingTrack(2));
    CHECK(w.trustedVst.isEmpty() && w.song.tracks[1].external==offline->tracks[1].external);
    CHECK(w.song.tracks[1].externalFx==offline->tracks[1].externalFx && w.song.tracks[2].ay==offline->tracks[2].ay);
    auto* sheet=w.findChild<QDialog*>("missingAssets");
    CHECK(sheet && sheet->isVisible() && !sheet->isModal());
    auto* tree=sheet->findChild<QTreeWidget*>("missingItems");
    CHECK(tree && tree->topLevelItemCount()==4);
    QStringList kinds;
    for(int i=0;i<tree->topLevelItemCount();++i)kinds<<tree->topLevelItem(i)->text(0);
    CHECK(kinds.contains("WAV") && kinds.contains("AyPlug") && kinds.contains("VST3") && kinds.contains("VST3 FX"));
    w.showMissingAssets();pump();
    CHECK(w.findChildren<QDialog*>("missingAssets").size()==1 && sheet->grab().save(dir+"/recovery.png"));
    sheet->reject();pump();
    CHECK(w.grab().save(dir+"/missing-three-four.png"));
    CHECK(list->count()==1 && page->items[0].missing() && !page->items[0].placeable());
    const auto r=a->audioRect(0);
    CHECK(!r.isEmpty() && r.left()==a->xAt(Step) && r.width()==a->xAt(Step+3*PPQ)-r.x());
    const auto scene=a->grab().toImage();
    const auto redProbe=scene.pixelColor(qRound((r.left()+3)*scene.devicePixelRatio()),qRound((r.top()+5)*scene.devicePixelRatio()));
    CHECK(redProbe.red()>145 && redProbe.green()<85 && redProbe.blue()<100);
    CHECK(a->fadeHandle(0,0,0,false)==QPoint(-1,-1));
    CHECK(a->audioHit(0,r.center()).index==0 && a->audioHit(0,QPoint(r.right()+1,r.center().y())).index==-1);
    drag(a,r.center(),r.center()+QPoint(73,0));
    CHECK(w.song.tracks[0].sample.region==audio.region);
    clickRow(list,0);key(*list,Qt::Key_Return);pump();
    sheet=w.findChild<QDialog*>("missingAssets");CHECK(sheet && sheet->isVisible());
    CHECK(w.relinkAudio(w.song.tracks[0].sample.data,spare));pump();
    CHECK(sheet->findChild<QTreeWidget*>("missingItems")->topLevelItemCount()==3);
    CHECK(!w.missingTrack(0) && w.missingTrack(1) && w.missingTrack(2));
    CHECK(w.song.tracks[0].sample.region==audio.region && a->audioRect(0).width()>r.width());
    CHECK(w.song.tracks[0].sample.data->pcm==audio.data->pcm && !page->items[0].missing());
    w.undo(false);pump();
    CHECK(w.missingTrack(0) && a->audioRect(0)==r);
    w.undo(true);pump();
    CHECK(!w.missingTrack(0) && w.song.tracks[0].sample.region==audio.region);
    w.load(Song::blank());pump();
    CHECK(!w.findChild<QDialog*>("missingAssets") && list->count()==0);


    // Two files with identical bytes have separate lifetimes, even if the
    // user decides against copying them only after both have been dropped.
    const auto left=tmp.filePath("Take A.wav"),right=tmp.filePath("Take B.wav");
    CHECK(QFile::copy(spare,left) && QFile::copy(spare,right));
    CHECK(placeAudio(w,0,readSourceWav(pathOf(left)),"Take A",0));
    CHECK(placeAudio(w,0,readSourceWav(pathOf(right)),"Take B",PPQ*3));
    CHECK(placeAudio(w,0,readSourceWav(pathOf(right)),"Take B",PPQ*6));pump();
    CHECK(list->count()==2 && page->items[0].uses==1 && page->items[1].uses==2);
    CHECK(w.saveProjectFolder(tmp.path(),"Linked",false,false));
    const auto linked=w.file;w.load(Song::blank());pump();
    CHECK(QFile::rename(left,left+".offline") && QFile::rename(right,right+".offline"));
    w.openFile(linked);pump();
    CHECK(list->count()==2 && page->items[0].missing() && page->items[1].missing());
    sheet=w.findChild<QDialog*>("missingAssets");CHECK(sheet);sheet->reject();pump();
    clickRow(list,1);key(*list,Qt::Key_Return);pump();
    sheet=w.findChild<QDialog*>("missingAssets");CHECK(sheet);
    tree=sheet->findChild<QTreeWidget*>("missingItems");
    CHECK(tree && tree->currentItem() && tree->currentItem()->text(1)=="Take B.wav");
    sheet->reject();pump();
    w.load(Song::blank());CHECK(QFile::rename(right+".offline",right));
    w.openFile(linked);pump();
    CHECK(w.file==linked && list->count()==2);
    CHECK(page->items[0].missing() && !page->items[1].missing() && page->items[1].uses==2);
    w.edit([&]{assets::detachAudio(w.song,0,0);});pump();
    CHECK(choose(context(list,0),"projectSelectUnused") && list->selectedItems().size()==1);
    CHECK(page->items[list->currentRow()].missing());
    CHECK(erase(true,0) && list->count()==1 && !w.missingTrack(0));
    CHECK(!w.findChild<QDialog*>("missingAssets"));
    CHECK(w.save(false));w.load(Song::blank());w.openFile(linked);pump();
    CHECK(list->count()==1 && page->items[0].uses==2 && !page->items[0].missing());
    CHECK(QFile::exists(left+".offline") && QFile::exists(right));

    // The full height of both tab rows, not just the text, is clickable.
    w.resize(980,600);w.prefs.touch=true;w.applyDensity();pump();
    for(auto* bar:{tabs,page->kinds}){
        CHECK(bar->isVisible());
        for(int i=0;i<bar->count();++i){
            const auto cell=bar->tabRect(i);
            CHECK(cell.height()>=44 && cell.width()>=44 && bar->rect().contains(cell));
            CHECK(bar->tabAt(cell.bottomLeft()+QPoint(2,-1))==i);
        }
    }
    CHECK(list->visualItemRect(list->item(0)).height()>=44 && page->more->height()>=44);
    CHECK(w.grab().save(dir+"/project-touch.png"));
    clickRow(list,0);key(*list,Qt::Key_Return);pump();
    CHECK(w.sound.previewing());
    tap(page->kinds,page->kinds->tabRect(ProjectBrowser::Patterns).center());pump();
    CHECK(!w.sound.previewing() && page->empty->isVisible());
    w.prefs.touch=false;w.applyDensity();pump();
    CHECK(tabs->tabRect(0).height()==32 && page->kinds->tabRect(0).height()==32);

    // Reusing the same row number and pattern ID in a different project
    // must not allow a stale popup action to mutate it.
    w.load(*session);pump();
    CHECK(list->count()==1);clickRow(list,0);
    QPointer<QMenu> previous=context(list,0);CHECK(previous);
    QPointer<QAction> duplicate=previous->findChild<QAction*>("projectDuplicate");CHECK(duplicate);
    w.load(*session);
    if(duplicate)duplicate->trigger();
    if(previous)previous->close();
    pump();
    CHECK(list->count()==1 && w.song.retainedPatterns.empty() && w.song==*session);
    return 0;
}
}
