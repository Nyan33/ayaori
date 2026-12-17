// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "control_lane.hpp"
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "src/devices/ui/insert_list.hpp"
#include "export.hpp"
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QEventLoop>
#include <QPushButton>
#include <QScrollArea>
#include <QTemporaryDir>
#include <cmath>

namespace ui {
int controlSmoke(const QString& dir){
    using namespace workflow;
    using devices::Master;
    using devices::FirstBus;
    using devices::Native;
    using devices::stripKey;
    using devices::ui::InsertList;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QScrollArea viewport;
    auto owner=std::make_unique<Window>(true,tmp.filePath("studio.json"),tmp.path());
    auto& w=*owner;
    const auto desktop=QSize(1280,720);
    w.resize(desktop);w.show();w.activateWindow();pump();
    if(w.size()!=desktop || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(860,650);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(desktop);w.show();viewport.show();viewport.activateWindow();pump();
    }
    const auto focus=[&]{w.window()->activateWindow();w.setFocus();pump();};
    const auto mixer=[&]{
        focus();
        if(w.mode!=View::Mixer){key(w,Qt::Key_F9);pump();}
        return w.mode==View::Mixer;
    };
    const auto widget=[&](QString id){return w.mixer->findChild<QWidget*>(id);};
    const auto create=[&](QWidget* control,QPoint point=QPoint(),bool physical=false,bool cancel=false){
        if(!control || !control->isEnabled() || !control->isVisible())return false;
        if(point.isNull())point=control->rect().center();
        if(viewport.widget() && control->window()==w.window())viewport.ensureWidgetVisible(control);
        bool done=false;
        QTimer::singleShot(0,&w,[&]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!menu)return;
            if(menu->objectName()!="parameterMenu" || menu->actions().isEmpty() ||
               menu->actions().front()->text()!="Create automation clip"){menu->close();return;}
            done=true;
            if(cancel)menu->close();
            else{
                menu->setActiveAction(menu->actions().front());
                key(*menu,Qt::Key_Return);
            }
        });
        if(physical)tap(control,point,Qt::RightButton);
        else{
            QContextMenuEvent event(QContextMenuEvent::Mouse,point,control->mapToGlobal(point));
            QApplication::sendEvent(control,&event);
        }
        pump();return done;
    };

    // No tracks and no running loop: one musical bar, clipped to a
    // mid-bar signature change. Cancellation must not create history.
    auto blank=std::make_unique<Song>(Song::blank(120));
    CHECK(blank->meter.set({2*PPQ,3,8}));
    w.load(*blank);pump();
    CHECK(!w.sound.looping() && mixer());
    CHECK(create(widget("balance16"),{},false,true));
    CHECK(w.song==*blank && !w.history.canUndo());
    // On an empty Master, the top button offers valid lane targets,
    // without arming a random plug-in or manufacturing a track.
    bool toolbarMenu=false;
    QTimer::singleShot(0,&w,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        auto* channel=menu->findChild<QMenu*>("toolbarAutomationChannel");
        toolbarMenu=menu->objectName()=="toolbarAutomationMenu" && channel &&
            channel->findChild<QAction*>("toolbarAutomationPan") && menu->findChild<QAction*>("toolbarAutomationTempo");
        toolbarMenu=toolbarMenu && w.transport->parentWidget()->grab().save(dir+"/Toolbar-Automation.png");
        menu->close();
    });
    tap(w.toolbarAutomation,w.toolbarAutomation->rect().center());pump();
    CHECK(toolbarMenu && w.song==*blank && !w.history.canUndo());
    bool toolbarPan=false;
    QTimer::singleShot(0,&w,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        auto* pan=menu->findChild<QAction*>("toolbarAutomationPan");
        toolbarPan=pan && pan->isEnabled();
        menu->close();
        if(toolbarPan)pan->trigger();
    });
    const auto topPos=w.toolbarAutomation->rect().center();
    QContextMenuEvent topContext(QContextMenuEvent::Mouse,topPos,w.toolbarAutomation->mapToGlobal(topPos));
    QApplication::sendEvent(w.toolbarAutomation,&topContext);pump();
    CHECK(toolbarPan && w.mode==View::Arrange);
    const auto master=controlTarget(stripKey(Master,Native::Pan));
    const auto* curve=w.song.find(master);
    CHECK(curve && curve->first==0 && curve->end==2*PPQ && curve->lane==-1);
    CHECK(curve->keys[0].value==ControlScale/2 && !w.song.trackCount());
    const auto id=curve->id;
    const auto rect=w.arrange->automationRect(id);
    CHECK(rect.isValid() && w.arrange->rowFor(-1,master)==0);
    CHECK(boundCaption(w.song,master)=="Master · Pan");
    bool edited=false;
    QTimer::singleShot(0,&w,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* value=d->findChild<QDoubleSpinBox*>("parameterValue");
        auto* buttons=d->findChild<QDialogButtonBox*>();
        if(!value || !buttons || value->minimum()!=-100 || value->maximum()!=100){d->reject();return;}
        value->setValue(-37.625);
        edited=true;buttons->button(QDialogButtonBox::Ok)->click();
    });
    sendMouse(w.arrange,rect.center(),QEvent::MouseButtonDblClick);pump();
    CHECK(edited && w.song.find(master) && std::abs(w.song.find(master)->info.native(
          w.song.find(master)->keys.front().value)+37.625)<1.e-6);
    CHECK(w.grab().save(dir+"/Master.png"));
    const auto numeric=std::make_unique<Song>(w.song);
    for(const bool accept:{false,true}){
        bool shaped=false;
        QTimer::singleShot(0,&w,[&]{
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            auto* plot=d->findChild<QWidget*>("automationPlot");
            auto* points=d->findChild<QListWidget*>("points");
            auto* bend=d->findChild<QSpinBox*>("bend");
            auto* buttons=d->findChild<QDialogButtonBox*>();
            if(!plot || !points || !bend || !buttons){d->reject();return;}
            const auto area=plot->rect().adjusted(13,13,-13,-13);
            const auto at=[&](double u,double v){
                return QPoint(area.left()+qRound(u*(area.width()-1)),area.bottom()-qRound(v*(area.height()-1)));
            };
            tap(plot,at(.5,.8));                         // new middle key
            drag(plot,at(.5,.8),at(.75,.95));           // edit value and time
            drag(plot,at(.375,(.311875+.95)/2),at(.375,(.311875+.95)/2)-QPoint(0,20));
            shaped=points->count()==3 && bend->value()==60 && d->grab().save(dir+"/Curve.png");
            buttons->button(accept?QDialogButtonBox::Ok:QDialogButtonBox::Cancel)->click();
            if(d->isVisible())d->reject();
        });
        sendMouse(w.arrange,rect.center(),QEvent::MouseButtonDblClick);pump();
        CHECK(shaped && w.song.find(master));
        if(!accept)CHECK(w.song==*numeric);
    }
    const auto& knots=w.song.find(master)->keys;
    CHECK(knots.size()==3 && knots[1].tick==PPQ*3/2 && knots.front().tension==60);
    w.undo();CHECK(w.song==*numeric);
    w.undo(true);CHECK(w.song.find(master)->keys.front().tension==60);
    w.undo();CHECK(w.song==*numeric);
    w.undo();CHECK(w.song.find(master)->keys.front().value==ControlScale/2);
    w.undo();CHECK(w.song==*blank && !w.history.canUndo());w.undo(true);pump();
    w.seek(3*PPQ);
    CHECK(mixer() && create(widget("balance16")));
    CHECK(w.song.automation.size()==2);
    const auto last=w.song.automation.back();
    CHECK(last.first==3*PPQ && last.end==3*PPQ+3*PPQ/2);
    w.seek(2*PPQ+Step/2);
    CHECK(mixer() && create(widget("balance16")));
    CHECK(w.song.automation.back().first==2*PPQ+Step && w.song.automation.back().end==last.first);
    w.undo();w.seek(3*PPQ);
    CHECK(mixer() && create(widget("balance16")));
    CHECK(w.arrange->selectedId==last.id && w.song.automation.size()==2);
    w.undo();CHECK(w.song.automation.size()==1);

    // Independent slots and editors; the second insert is not the first.
    auto fixture=std::make_unique<Song>(Song::blank(120));
    CHECK(fixture->activate(0));
    fixture->tracks[0].name="Lead";
    fixture->tracks[0].generator=2;
    fixture->tracks[0].clips[0].notes.push_back({fixture->nextId++,0,PPQ,60,106});
    auto& bus=fixture->rack.bus[0];
    const int first=bus.append(devices::Fx::Delay),second=bus.append(devices::Fx::Delay);
    bus.find(second)->mix=27;
    fixture->cycle={PPQ,3*PPQ};
    w.load(*fixture);pump();
    CHECK(mixer());w.mixer->inspect(0);pump();
    auto* list=dynamic_cast<InsertList*>(widget("insertList"));CHECK(list);
    w.sound.loop(false);w.loop->setChecked(false);
    const auto mix=controlTarget(devices::insertKey(0,*bus.find(second),Native::Mix));
    {
        const auto firstMix=controlTarget(devices::insertKey(0,*bus.find(first),Native::Mix));
        const auto param=controlTarget(devices::insertKey(0,*bus.find(second),Native::Feedback));
        tap(list,list->bounds(first,InsertList::Name).center());pump();
        tap(list,list->bounds(second,InsertList::Name).center());pump();
        auto* editor=effectDialog(w,0,second);
        auto* other=effectDialog(w,0,first);
        CHECK(editor && other && editor!=other);
        auto* arm=editor->findChild<QAbstractButton*>("captureArm");
        auto* dial=editor->findChild<QWidget*>("feedback");
        auto* neighbor=other->findChild<QWidget*>("feedback");
        CHECK(arm && arm->isEnabled() && dial && neighbor);
        const auto listen=[&]{
            editor->activateWindow();pump();tap(arm,arm->rect().center());pump();
            return arm->isChecked();
        };
        const auto top=[&]{
            focus();
            tap(w.toolbarAutomation,w.toolbarAutomation->rect().center());pump();
            return arm->isChecked() && !QApplication::activePopupWidget();
        };
        CHECK(w.mixer->selectedInsert()==second);
        CHECK(top());key(*editor,Qt::Key_Escape);
        CHECK(!arm->isChecked() && editor->isVisible() && w.song==*fixture);
        CHECK(top() && w.song==*fixture && !w.history.canUndo());
        key(*neighbor,Qt::Key_Up);pump();
        CHECK(arm->isChecked() && w.song.automation.empty() && w.song!=*fixture);
        w.undo();CHECK(w.song==*fixture && arm->isChecked());
        CHECK(editor->grab().save(dir+"/Armed.png"));
        key(*dial,Qt::Key_Up);pump();
        CHECK(!arm->isChecked() && w.song.find(param) && w.song.automation.size()==1);
        CHECK(w.song.rack==fixture->rack && w.song.find(param)->info.initial>28);
        w.undo();CHECK(w.song==*fixture);
        CHECK(mixer() && listen());
        const auto pos=list->bounds(second,InsertList::Mix).center();
        drag(list,pos,pos-QPoint(0,18));pump();
        CHECK(w.mode==View::Arrange && !arm->isChecked());
        CHECK(w.song.find(mix) && !w.song.find(firstMix) && w.song.automation.size()==1);
        CHECK(w.song.find(mix)->keys[0].value==450000000 && w.song.rack==fixture->rack);
        w.undo();CHECK(w.song==*fixture);
        w.undo(true);CHECK(w.song.find(mix));
        editor->close();other->close();pump();
        CHECK(mixer());
        drag(list,list->bounds(second,InsertList::Grip).center(),list->bounds(first,InsertList::Grip).center());pump();
        CHECK(w.song.rack.bus[0].entries[0].id==second && w.song.find(mix) && !w.song.find(firstMix));
        const auto play=[&]{
            w.stop();w.sound.loop(false);w.sound.seek(0);
            std::vector<float> output(4*Rate);
            if(!w.sound.start())return std::vector<float>{};
            for(int i=0;i<2*Rate;i+=173)w.sound.pull(output.data()+2*i,std::min(173,2*Rate-i));
            w.stop();return output;
        };
        // Change the real second delay's wet/dry by dragging its endpoint
        // and then the midpoint diamond in Arrangement. Equal endpoints
        // would not prove that the curvature reached the audio engine.
        w.changeView(View::Arrange);pump();
        auto* arrangement=w.arrange;
        const int shapeId=w.song.find(mix)->id;
        arrangement->page.first=0;arrangement->page.length=8*PPQ;
        arrangement->sync();arrangement->reveal(0,shapeId);pump();
        auto endpoint=[&](bool end){
            const auto& keys=w.song.find(mix)->keys;
            return arrangement->automationPoint(shapeId,end?keys.back():keys.front());
        };
        drag(arrangement,endpoint(true),arrangement->automationPoint(shapeId,{3*PPQ,ControlScale,false}));pump();
        CHECK(w.song.find(mix)->keys.back().value==ControlScale);
        const auto straight=play();CHECK(straight.size()==4*Rate);
        const QPoint diamond=(endpoint(false)+endpoint(true))/2;
        drag(arrangement,diamond,diamond-QPoint(0,24));pump();
        CHECK(w.song.find(mix)->keys[0].tension==72 && w.song.find(mix)->keys.size()==2);
        CHECK(w.grab().save(dir+"/Bend.png"));
        const auto active=play();CHECK(active.size()==4*Rate);
        CHECK(std::equal(active.begin(),active.begin()+Rate,straight.begin()));
        CHECK(!std::equal(active.begin()+Rate,active.begin()+3*Rate,straight.begin()+Rate));
        w.undo();CHECK(play()==straight);w.undo(true);CHECK(play()==active);
        w.edit([&]{w.song.automation.clear();});
        const auto neutral=play();CHECK(neutral.size()==active.size());
        CHECK(std::equal(active.begin(),active.begin()+Rate,neutral.begin()));
        CHECK(!std::equal(active.begin()+Rate,active.end(),neutral.begin()+Rate));
        w.undo();CHECK(play()==active);
        const auto project=tmp.filePath("Captured.ayaori");
        const auto saved=std::make_unique<Song>(w.song);CHECK(w.saveAs(project));
        w.load(*blank);w.openFile(project);pump();
        CHECK(w.song==*saved && w.song.find(mix) && !w.song.find(firstMix));
        CHECK(play()==active);
        ExportSpec options;options.end=4*PPQ;options.encoding=Encoding::Pcm16;
        const auto file=pathOf(tmp.filePath("Capture.wav"));
        exportSong(w.song,file,options);
        const auto bounce=readWav(file);
        CHECK(bounce && bounce->pcm.size()==active.size());
        for(size_t n=0;n<active.size();++n)CHECK(std::abs(quantize(active[n])-bounce->pcm[n])<=1);
        w.load(*fixture);pump();
        CHECK(mixer());w.mixer->inspect(0);pump();
        list=dynamic_cast<InsertList*>(widget("insertList"));CHECK(list);
        w.sound.loop(false);w.loop->setChecked(false);
        std::puts("Toolbar armed Delay #2: other window ignored, Mix 27->45, one Undo, reordered and reopened WAV matches.");
    }
    CHECK(create(list,list->bounds(second,InsertList::Mix).center(),true));
    CHECK(w.song.find(mix) && w.song.find(mix)->first==PPQ && w.song.find(mix)->end==3*PPQ);
    CHECK(w.song.find(mix)->keys[0].value==270000000);
    CHECK(!w.song.find(controlTarget(devices::insertKey(0,*bus.find(first),Native::Mix))));
    CHECK(mixer() && create(list,list->bounds(second,InsertList::Power).center(),true));
    const auto bypass=controlTarget(devices::insertKey(0,*bus.find(second),Native::Bypass),true);
    CHECK(w.song.find(bypass) && w.song.find(bypass)->keys[0].hold);
    CHECK(mixer());tap(list,list->bounds(second,InsertList::Name).center());pump();
    auto* effect=effectDialog(w,0,second);CHECK(effect);
    CHECK(create(effect->findChild<QWidget*>("feedback"),{},true));
    const auto param=controlTarget(devices::insertKey(0,*bus.find(second),Native::Feedback));
    CHECK(w.song.find(param) && !w.song.find(controlTarget(devices::insertKey(0,*bus.find(first),Native::Feedback))));
    CHECK(w.song.find(param)->target.key.instance==second);
    w.edit([&]{w.song.rack.bus[0].move(second,0);});pump();
    CHECK(w.song.find(param) && w.song.rack.bus[0].entries[0].id==second);
    effect->close();pump();focus();
    CHECK(w.grab().save(dir+"/Slots.png"));
    const auto before=std::make_unique<Song>(w.song);
    w.edit([&]{w.song.rack.bus[0].replace(second,devices::Fx::Delay);});pump();
    CHECK(!w.song.find(param) && !w.song.find(bypass) && !w.song.find(mix));
    CHECK(w.song.automation.size()==3 && w.arrange->rows.size()==4);
    for(const auto& clip:w.song.automation){
        CHECK(clip.target.key.orphan && w.arrange->rowFor(-1,clip.target)>=0);
        CHECK(boundCaption(w.song,clip.target).startsWith("Missing · Lead · Stereo delay #"));
    }
    CHECK(w.grab().save(dir+"/Missing.png"));
    w.undo();CHECK(w.song==*before);w.undo(true);pump();
    w.removeAutomation(w.song.automation.front().id);CHECK(w.song.automation.size()==2);
    w.undo();CHECK(w.song.automation.size()==3);w.undo();CHECK(w.song==*before);
    w.edit([&]{w.song.removeTrack(0);});pump();
    CHECK(!w.song.trackCount() && w.song.automation.size()==3 && w.arrange->rows.size()==3);
    w.edit([&]{w.song.activate(0);w.song.rack.bus[0].append(devices::Fx::Delay);
                         w.song.rack.bus[0].append(devices::Fx::Delay);});pump();
    CHECK(!w.song.find(param) && w.arrange->rows.size()==4);
    w.undo();w.undo();CHECK(w.song==*before);
    // A group has its own lane, not the underlying selected instrument.
    w.edit([&]{w.song.rack.routing.groups.front().name="Pre-Master";});pump();
    CHECK(mixer() && create(widget("gain17")));
    const auto group=controlTarget(stripKey(FirstBus,Native::Gain));
    CHECK(w.song.find(group) && w.song.find(group)->lane==-1 && w.arrange->rowFor(-1,group)>=0);
    w.edit([&]{w.song.rack.removeBus(FirstBus);});pump();
    CHECK(!w.song.find(group) && w.song.automation.back().target.key.orphan);
    std::puts("Parameter menus: empty Master, musical ranges, native values, independent inserts, Missing and Undo.");
    return 0;
}
}
