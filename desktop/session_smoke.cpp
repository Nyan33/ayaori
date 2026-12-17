// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "channels.hpp"
#include "browser.hpp"
#include <QElapsedTimer>
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "export.hpp"
#include "src/devices/ui/insert_list.hpp"
#include <QDialog>
#include <QDir>
#include <QLineEdit>
#include <QListView>
#include <QScrollArea>
#include <QTemporaryDir>

namespace ui {
namespace workflow {
using devices::Master;
using devices::ui::InsertList;
void pump(){
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
}
bool choose(Window& w, QAbstractButton* opener, const QString& id){
    if(!opener || !opener->isVisible() || !opener->isEnabled())return false;
    tap(opener,opener->rect().center());pump();
    if(opener->objectName()=="addFx" || opener->objectName()=="nextInsert"){
        const bool ok=selectMixerTool(id);
        w.window()->activateWindow();w.setFocus();pump();
        return ok;
    }
    auto* picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if(!picker)return false;
    auto* list=picker->findChild<QListView*>("catalogResults");
    if(!list)return false;
    for(int row=0;row<list->model()->rowCount();++row){
        auto index=list->model()->index(row,0);
        if(index.data(Qt::UserRole).toString()!=id)continue;
        list->setCurrentIndex(index);
        list->setFocus();
        key(*list,Qt::Key_Return);pump();
        w.window()->activateWindow();w.setFocus();pump();
        return !QApplication::activeModalWidget();
    }
    picker->reject();pump();return false;
}
}
// One continuous first run. No demo, seeded Song or pre-selected instrument.
int sessionSmoke(const QString& dir){
    using namespace workflow;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QScrollArea viewport;
    const auto folder=tmp.filePath("Studio");
    CHECK(QDir().mkpath(folder));
    // User-supplied WAVs, outside the installed application. This fixture
    // deliberately contains no plug-in and does not seed the session.
    auto source=compile(demo());source.frames=Rate/4;
    for(const auto& name:QStringList{"Lead","Bass","Drums"}){
        source.frames+=100;
        writeWav(source,pathOf(folder+"/"+name+".wav"));
    }
    auto owner=std::make_unique<Window>(true,tmp.filePath("studio.json"),folder);
    auto& w=*owner;auto* a=w.arrange;auto* r=w.roll;
    const QSize size(1440,900);
    w.resize(size);w.show();w.activateWindow();pump();
    if(w.size()!=size || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(size);w.show();viewport.show();viewport.activateWindow();pump();
    }
    CHECK(w.size()==size && w.song.trackCount()==0 && a->isVisible());
    CHECK(!r->isVisible() && !w.status->isVisible() && !w.history.canUndo());
    CHECK(w.grab().save(dir+"/empty.png"));
    CHECK(sampleRoot(w.song.tracks[0],0)==60 && sampleRoot(w.song.tracks[1],1)==60);
    auto text=QString(47,QChar('A'))+QString::fromUtf8("\xf0\x9f\x8e\xb9");
    CHECK(trackLabel(text)==text.left(47));
    auto openRoll=[&](int t){
        if(!a->isVisible() || !a->rect().contains(a->cell(t,0).center()))return false;
        sendMouse(a,a->cell(t,0).center(),QEvent::MouseButtonDblClick);pump();
        return r->isVisible() && !a->isVisible() && w.track==t && !w.slot;
    };
    auto draw=[&](int step,int pitch){
        auto point=r->noteRect({0,step*Step,Step,pitch,96}).center();
        if(!r->gridRect().contains(point))return false;
        const auto count=w.clip().notes.size();
        tap(r,point);
        return w.clip().notes.size()==count+1 && w.clip().notes.back().pitch==pitch;
    };
    auto addWav=[&](QString name){
        auto* b=w.browser;
        if(!b->isVisible())w.toggleBrowser();
        if(!b->view->isVisible())return false;
        const auto file=folder+"/"+name+".wav";
        QElapsedTimer clock;clock.start();
        while(b->filtered->rowCount(b->view->rootIndex())<3 && clock.elapsed()<5000)pump();
        auto idx=b->filtered->mapFromSource(b->fs->index(file));
        if(!idx.isValid())return false;
        b->view->setCurrentIndex(idx);
        while((b->selection!=file || !b->sample) && clock.elapsed()<5000)pump();
        if(!b->sample || !b->assign->isVisible() || !b->assign->isEnabled())return false;
        tap(b->assign,b->assign->rect().center());
        w.window()->activateWindow();w.setFocus();pump();
        return w.song.tracks[w.track].sample.data && w.song.tracks[w.track].sample.rootKey==60;
    };
    CHECK(addWav("Lead") && w.song.trackCount()==1);
    {
        const auto before=std::make_unique<Song>(w.song);
        const auto saved=std::make_unique<Song>(w.saved);
        auto* replace=w.findChild<QAction*>("sampleChangeSource");
        CHECK(replace);replace->trigger();pump();
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        CHECK(dialog && dialog->objectName()=="instrumentCatalog");
        auto* items=dialog->findChild<QListView*>("catalogResults");
        CHECK(items && !items->model()->rowCount());
        key(*dialog,Qt::Key_Escape);w.window()->activateWindow();w.setFocus();pump();
        CHECK(w.track==0 && w.song==*before && w.saved==*saved && w.history.canUndo());
    }
    CHECK(openRoll(0));
    // The first track uses the sample's root, not the legacy drum layout.
    key(*w.scaleMode,Qt::Key_Down);key(*w.scaleMode,Qt::Key_Down);
    CHECK(w.song.scaleMode==2 && !w.song.scaleSnap);
    CHECK(sampleRoot(w.song.tracks[0],0)==60);
    tap(w.scaleSnap,w.scaleSnap->rect().center());CHECK(w.song.scaleSnap);
    const int line[]={60,63,67,70,68,67,63,62,60,67,68,72,70,67,63,62};
    for(int i=0;i<16;++i)CHECK(draw(i*4,line[i]));
    key(w,Qt::Key_D,Qt::ControlModifier|Qt::ShiftModifier);CHECK(w.slot==1 && w.clip().notes.size()==16);
    const auto first=w.song.tracks[0];
    key(w,Qt::Key_F7);CHECK(a->isVisible() && w.mode==View::Arrange);
    for(int t=1;t<=3;++t){
        CHECK(addWav(t==1?"Bass":t==2?"Drums":"Lead"));
        CHECK(w.track==t && w.song.trackCount()==t+1 && w.song.tracks[0]==first && openRoll(t));
        // A filename does not turn a single WAV into a mapped drum kit.
        CHECK(w.scaleSnap->isVisible() && w.scaleSnap->isChecked());
        for(int i=0;i<8;++i){
            const int pitch=t==1?(i%4==3?55:48):t==2?(i%2?62:60):(i%2?67:60);
            CHECK(draw(i*8,pitch));
        }
        key(w,Qt::Key_F7);
    }
    auto at=[&](int q){return QPoint(a->xAt(q*PPQ),27);};
    drag(a,at(2),at(10),Qt::ControlModifier);CHECK((w.song.cycle==Cycle{2*PPQ,10*PPQ}) && w.sound.looping());
    tap(a,a->cell(0,0).center());
    bool selected=false;
    QTimer::singleShot(0,&w,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        for(auto* item:menu->actions())if(item->objectName()=="createCurve"+QString::number(int(Param::Gain))){
            selected=true;item->trigger();break;
        }
        menu->close();
    });
    tap(a->addCurve,a->addCurve->rect().center());pump();
    auto* gain=w.song.find({Param::Gain,1});CHECK(selected && gain && gain->lane==0);
    const int id=gain->id;
    const auto end=a->automationPoint(id,gain->keys.back());
    drag(a,end,a->automationPoint(id,{10*PPQ,20,false}));
    const auto rect=a->automationRect(id);
    const QPoint body(a->xAt(5*PPQ),rect.top()+8);
    sendMouse(a,body,QEvent::MouseMove,Qt::NoButton);
    CHECK(a->cursor().shape()==Qt::ArrowCursor);
    drag(a,body,{body.x(),a->cell(1,0).center().y()});
    const auto* curve=w.song.clipById(id);
    CHECK(curve && curve->target.owner==1 && curve->lane==1 && curve->keys.back().value<28);
    CHECK(w.grab().save(dir+"/arrange.png"));
    // The offscreen backend leaves focus on a dismissed popup. Give the
    // real window focus before sending the same shortcut as a keyboard.
    w.window()->activateWindow();a->setFocus();pump();
    key(w,Qt::Key_F9);pump();CHECK(w.mixer->isVisible());
    CHECK(w.mixer->selectedBus()==0 && w.track==0 && w.sound.monitor.focus==0);
    auto* bass=w.findChild<QAbstractButton*>("bus1");
    CHECK(bass && bass->isVisible() && bass->accessibleName()=="Inspect Bass");
    tap(bass,bass->rect().center());pump();
    CHECK(w.track==1 && w.mixer->selectedBus()==1 && w.sound.monitor.focus==1);
    auto* master=w.findChild<QWidget*>("bus"+QString::number(Master));
    CHECK(master && master->isVisible());
    tap(master,master->rect().center());pump();
    CHECK(w.mixer->selectedBus()==Master && w.track==1);
    auto* plus=w.findChild<QAbstractButton*>("nextInsert");
    CHECK(choose(w,plus,"delay") && choose(w,plus,"delay"));
    auto* list=dynamic_cast<InsertList*>(w.findChild<QWidget*>("insertList"));
    CHECK(list && list->isVisible() && w.song.rack.bus[Master].count==2);
    tap(list,list->bounds(1,InsertList::Power).center());
    const auto mix=list->bounds(2,InsertList::Mix).center();
    drag(list,mix,mix+QPoint(0,65));
    CHECK(!w.song.rack.bus[Master].find(1)->enabled());
    CHECK(w.song.rack.bus[Master].find(2)->enabled() && w.song.rack.bus[Master].find(2)->mix==35);
    auto snapshot=std::make_unique<Song>(w.song);
    const auto path=dir+"/First-Session.ayaori";
    CHECK(w.saveAs(path));
    key(w,Qt::Key_N,Qt::ControlModifier);CHECK(w.song.trackCount()==0 && a->isVisible());
    w.openFile(path);pump();CHECK(w.song==*snapshot && !w.history.canUndo() && w.mode==View::Arrange);
    CHECK(w.sound.looping() && w.song.trackCount()==4 && w.track==0);
    CHECK(openRoll(0) && w.scaleSnap->isChecked() && r->bases[0]<=60 && r->bases[0]+r->rows>72);
    CHECK(w.grab().save(dir+"/piano.png"));
    // The reopened project must play the exact mix just exported, including
    // automation, the fourth track, and only the active master insert.
    w.stop();w.sound.loop(false);w.sound.collect();
    auto out=pathOf(tmp.filePath("First-Session.wav"));
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=8*PPQ;
    exportSong(w.song,out,spec);
    auto offline=readWav(out);CHECK(offline && offline->pcm.size()==Rate*8);
    CHECK(w.sound.start());
    std::array<float,1024> audio{};
    bool heard=false;
    for(int pos=0;pos<4*Rate;pos+=512){
        const int n=std::min(512,4*Rate-pos);
        w.sound.pull(audio.data(),n);
        for(int i=0;i<2*n;++i){
            const auto v=quantize(audio[i]);heard|=std::abs(v)>256;
            CHECK(std::abs(v-offline->pcm[pos*2+i])<=1);
        }
    }
    CHECK(heard);
    std::puts("New project -> 4 instruments -> notes, scale and independent duplicate -> loop and inline automation -> two Master inserts -> reopen -> 192000 frames of Play vs WAV");
    return 0;
}
} // namespace ui
