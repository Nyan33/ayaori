// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "load_meter.hpp"
#include "browser.hpp"
#include <QTabWidget>
#include "smoke_input.hpp"
#include "fx_workflow.hpp"
#include "src/devices/ui/insert_list.hpp"
#include <QAccessible>
#include <QDialog>
#include <QEventLoop>
#include <QDir>
#include <QLineEdit>
#include <QListView>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTemporaryDir>
#include <memory>
#include <cmath>

namespace ui {
namespace {
using devices::DeviceRack;
using devices::Master;
using devices::ui::InsertList;

void pump(){
    QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
    QApplication::processEvents();
    QApplication::processEvents();
}

int tempoTest(Window& w,const QString& dir){
    auto* box=w.tempo;
    auto* field=box->findChild<QLineEdit*>();
    CHECK(field && field->isVisible() && !box->isReadOnly());
    auto doubleClick=[&](QPoint p){
        auto* target=box->childAt(p);
        if(!target)target=box;
        const auto local=target->mapFrom(box,p);
        tap(target,local);
        sendMouse(target,local,QEvent::MouseButtonDblClick);
        sendMouse(target,local,QEvent::MouseButtonRelease);
        pump();
    };
    auto typeBpm=[&](int bpm){
        for(const auto digit:QString::number(bpm)){
            const int code=Qt::Key_0+digit.digitValue();
            QKeyEvent press(QEvent::KeyPress,code,Qt::NoModifier,QString(digit));
            QKeyEvent release(QEvent::KeyRelease,code,Qt::NoModifier,QString(digit));
            QApplication::sendEvent(box,&press);
            QApplication::sendEvent(box,&release);
        }
        key(*box,Qt::Key_Return);
        pump();
    };
    const auto at=box->rect().center();
    const auto advance=field->fontMetrics().horizontalAdvance("BP");
    for(auto offset:{advance,0,-advance,1-at.x()}){
        const auto before=w.song.bpm;
        doubleClick(at+QPoint(offset,0));
        CHECK(box->hasFocus() && field->selectedText()==QString::number(before));
        if(offset==advance)CHECK(box->grab().save(dir+"/Tempo-number.png"));
        const int expected=offset==0?92:136;
        typeBpm(expected);
        CHECK(w.song.bpm==expected && box->value()==expected && box->suffix()==" BPM");
        w.setFocus();key(w,Qt::Key_Z,Qt::ControlModifier);
        CHECK(w.song.bpm==before && box->value()==before && !w.history.canUndo());
    }
    CHECK(w.placeAutomation(Tempo,-1,0,4*PPQ)>0 && box->isReadOnly());
    const auto fixed=w.song;
    doubleClick(at+QPoint(advance,0));typeBpm(149);
    CHECK(box->isReadOnly() && w.song==fixed);
    w.setFocus();w.newProject();pump();
    return 0;
}

int keyGeometryTest(){
    // A wide label must not distort either shoulder, or leave a translucent
    // crack between the three slices at a fractional monitor scale.
    for(qreal dpr:{1.,1.25,1.5,2.}){
        for(int state:{0,1,2}){
            auto paint=[&](int width){
                QImage pic(qRound(width*dpr),qRound(32*dpr),QImage::Format_ARGB32_Premultiplied);
                pic.setDevicePixelRatio(dpr);pic.fill(Qt::transparent);
                QPainter pen(&pic);
                drawKeycap(pen,QRect(0,0,width,32),state==1,state==2);
                pen.end();
                return pic;
            };
            const auto shortKey=paint(40), longKey=paint(144);
            const int edge=qRound(8*dpr);
            for(int y=0;y<shortKey.height();++y){
                for(int x=0;x<edge;++x){
                    CHECK(shortKey.pixel(x,y)==longKey.pixel(x,y));
                    CHECK(shortKey.pixel(shortKey.width()-1-x,y)==longKey.pixel(longKey.width()-1-x,y));
                }
            }
            for(int x=edge;x<longKey.width()-edge;++x)CHECK(qAlpha(longKey.pixel(x,longKey.height()/2))==255);
        }
    }
    return 0;
}

int menuTest(Window& w,const QString& dir){
    CHECK(keyGeometryTest()==0);
    auto* bar=w.menus;
    auto* accessible=QAccessible::queryAccessibleInterface(bar);
    CHECK(accessible && accessible->role()==QAccessible::MenuBar);
    if(!bar->fontMetrics().inFont('F')){
        std::fprintf(stderr,"Qt %s has no UI glyphs. Check the installed fonts and QT_QPA_FONTDIR.\n",
                     qPrintable(QApplication::platformName()));
        return 1;
    }
    if(!bar->isVisible())
        std::fprintf(stderr,"Menu collapsed: window %d, menu %d, time %d, font %s\n",
                     w.width(),bar->sizeHint().width(),w.time->minimumWidth(),qPrintable(bar->fontInfo().family()));
    CHECK(bar->isVisible());
    CHECK(bar->actions().size()==6);
    CHECK(!bar->isNativeMenuBar());
    CHECK(bar->height()==32 && bar->cursor().shape()==Qt::ArrowCursor);
    for(auto* item:bar->actions()){
        const auto key=bar->actionGeometry(item);
        CHECK(item->menu() && item->isEnabled() && bar->actionAt(key.center())==item);
        CHECK(bar->rect().contains(key) && key.height()==32);
    }
    const auto file=bar->actionGeometry(w.fileMenu->menuAction());
    // A continuous lip must have no vertical dividers between adjacent
    // controls. Use the actual pixels of the top and bottom rails; the
    // interior of each key is free to move independently.
    for(auto* strip:{static_cast<QWidget*>(bar),w.play->parentWidget(),w.browseButton->parentWidget()}){
        auto image=strip->grab().toImage();
        const int guard=qRound(8*image.devicePixelRatio());
        for(int y:{0,image.height()-1})for(int x=guard;x<image.width()-guard;++x)
            CHECK(image.pixel(x,y)==image.pixel(guard,y));
    }
    CHECK(w.transport->parentWidget()->grab().save(dir+"/Toolbar-normal.png"));
    CHECK(w.grab(QRect(0,0,bar->width()+14,50)).save(dir+"/Menu-sockets.png"));
    const auto raised=bar->grab(file).toImage();
    sendMouse(bar,file.center(),QEvent::MouseMove,Qt::NoButton);pump();
    const auto hovered=bar->grab(file).toImage();
    CHECK(raised!=hovered && bar->activeAction()==w.fileMenu->menuAction());
    sendMouse(bar,file.center(),QEvent::MouseButtonPress);pump();
    CHECK(QApplication::activePopupWidget()==w.fileMenu && w.fileMenu->isVisible());
    const auto pressed=bar->grab(file).toImage();
    CHECK(pressed!=raised && pressed!=hovered && bar->actionGeometry(w.fileMenu->menuAction())==file);
    // Press and hover change the physical cap, never its fixed socket.
    const int outerBand=std::max(1,int(raised.devicePixelRatio()));
    for(int y=0;y<raised.height();++y)for(int x=0;x<raised.width();++x){
        if(y>=outerBand && y<raised.height()-outerBand && x>=outerBand && x<raised.width()-outerBand)continue;
        CHECK(raised.pixel(x,y)==pressed.pixel(x,y) && raised.pixel(x,y)==hovered.pixel(x,y));
    }
    sendMouse(bar,file.center(),QEvent::MouseButtonRelease);pump();
    key(*w.fileMenu,Qt::Key_Down);pump();
    CHECK(w.fileMenu->activeAction() && w.fileMenu->isVisible());
    // Popups are separate Qt top-levels. Capture the two live widgets in
    // window coordinates, without reading any other window on the desktop.
    auto snapshot=w.grab();
    w.fileMenu->render(&snapshot,w.mapFromGlobal(w.fileMenu->mapToGlobal(QPoint())));
    CHECK(snapshot.save(dir+"/Menu-file.png"));
    auto opened=w.grab(QRect(0,0,w.width(),50+w.fileMenu->height()));
    w.fileMenu->render(&opened,w.mapFromGlobal(w.fileMenu->mapToGlobal(QPoint())));
    CHECK(opened.save(dir+"/Open-file.png"));
    auto detail=w.grab(QRect(0,0,bar->width()+14,50+w.fileMenu->height()));
    w.fileMenu->render(&detail,w.mapFromGlobal(w.fileMenu->mapToGlobal(QPoint())));
    CHECK(detail.save(dir+"/File-socket.png"));
    key(*w.fileMenu,Qt::Key_Right);pump();
    CHECK(QApplication::activePopupWidget()==w.editMenu);
    key(*w.editMenu,Qt::Key_Escape);pump();
    CHECK(!QApplication::activePopupWidget());
    w.window()->activateWindow();w.setFocus();pump();
    key(w,Qt::Key_F,Qt::AltModifier);pump();
    CHECK(QApplication::activePopupWidget()==w.fileMenu);
    key(*w.fileMenu,Qt::Key_Escape);pump();
    bar->setFocus(Qt::MenuBarFocusReason);pump();
    key(*bar,Qt::Key_Right);pump();
    CHECK(bar->hasFocus() && bar->activeAction());
    CHECK(w.transport->parentWidget()->grab().save(dir+"/Toolbar-focus.png"));
    w.setFocus();pump();
    const auto original=w.prefs;
    auto touch=original;touch.touch=true;
    w.applyPreferences(touch);pump();
    CHECK(bar->isVisible() && bar->height()==44);
    for(auto* item:bar->actions())CHECK(bar->actionGeometry(item).height()==44);
    CHECK(w.transport->parentWidget()->grab().save(dir+"/Toolbar-touch.png"));
    w.resize(820,570);pump();
    CHECK(w.touchMenu->isVisible() && !bar->isVisible());
    bool compact=false;
    QTimer::singleShot(0,&w,[&]{
        auto* menu=w.touchMenu->menu();
        compact=menu==QApplication::activePopupWidget() && menu->actions()==bar->actions();
        menu->close();
    });
    w.touchMenu->showMenu();pump();
    CHECK(compact && !QApplication::activePopupWidget());
    w.resize(1440,900);
    w.applyPreferences(original);w.window()->activateWindow();w.setFocus();pump();
    CHECK(bar->isVisible() && bar->height()==32);
    return 0;
}

int soundRailTest(Window& w,const QString& dir){
    const auto normal=w.prefs;
    auto* rail=w.transport->parentWidget();
    auto* meter=w.audioMeter;
    auto popup=[&](int page,bool shortcut=false){
        bool seen=false;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* where=dialog->findChild<QTabWidget*>("preferencesTabs");
            seen=where && where->currentIndex()==page;
            dialog->reject();
        });
        if(shortcut)key(w,Qt::Key_Comma,Qt::ControlModifier);
        else w.optionsMenu->actions().at(page)->trigger();
        w.activateWindow();w.setFocus();pump();return seen;
    };
    CHECK(meter->toolTip().contains("idle") && !meter->toolTip().contains("0%"));
    const auto idle=meter->grab().toImage();
    CHECK(rail->grab().save(dir+"/Header-idle.png"));
    for(int page=0;page<5;++page)CHECK(popup(page));
    key(w,Qt::Key_O,Qt::AltModifier);pump();
    CHECK(QApplication::activePopupWidget()==w.optionsMenu);
    auto shot=w.grab();
    w.optionsMenu->render(&shot,w.mapFromGlobal(w.optionsMenu->mapToGlobal(QPoint())));
    CHECK(shot.save(dir+"/Menu-options.png"));
    key(*w.optionsMenu,Qt::Key_Escape);w.activateWindow();w.setFocus();pump();
    CHECK(w.prefs==normal);
    w.load(demo());pump();
    CHECK(w.mode==View::Arrange && w.browser->isVisible());
    tap(w.browseButton,w.browseButton->rect().center());
    CHECK(!w.browser->isVisible() && !w.browseButton->isChecked());
    key(w,Qt::Key_B,Qt::ControlModifier);
    CHECK(w.browser->isVisible() && w.browseButton->isChecked());
    key(w,Qt::Key_F7);CHECK(w.mode==View::Piano && !w.browser->isVisible() && !w.browseButton->isChecked());
    key(w,Qt::Key_F9);CHECK(w.mode==View::Mixer && !w.browser->isVisible() && !w.browseButton->isChecked());
    key(w,Qt::Key_F6);CHECK(w.mode==View::Arrange && w.browser->isVisible() && w.browseButton->isChecked());
    // Simulate device cadence, but measure actual processing, never a fake %
    // or an artificial delay. This UI exercise uses the real QIODevice reader.
    std::array<char,4096> pcm{};
    bool good=true;
    QTimer reader;
    QObject::connect(&reader,&QTimer::timeout,&w,[&]{good&=w.sound.read(pcm.data(),pcm.size())==int(pcm.size());});
    auto waitRead=[]{
        QEventLoop loop;
        QTimer::singleShot(200,&loop,&QEventLoop::quit);
        loop.exec();pump();
    };
    reader.start(21);w.play->click();waitRead();
    CHECK(good && w.sound.playing() && w.sound.audioLoad().active);
    CHECK(meter->toolTip().contains("Average") && meter->toolTip().contains("Peak"));
    CHECK(meter->grab().toImage()!=idle && rail->grab().save(dir+"/Header-1440.png"));
    std::printf("Measured audio load: %s\n",meter->toolTip().toUtf8().constData());
    for(int width:{1440,1060,911,820}){
        auto preference=normal;preference.touch=width==820;
        w.applyPreferences(preference);w.resize(width,570);pump();
        CHECK(rail->width()==width && meter->isVisible());
        const auto bounds=[&](QWidget* x){return QRect(x->mapTo(rail,QPoint()),x->size());};
        CHECK(rail->rect().contains(bounds(meter)) && bounds(meter).right()<bounds(w.browseButton).left());
        CHECK(bounds(w.tempo).right()+11<bounds(meter).left());
        CHECK(bounds(w.browseButton).right()<bounds(w.views[0]).left());
        CHECK(w.toolbarAutomation->isVisible() && w.toolbarAutomation->isEnabled());
        CHECK(w.toolbarAutomation->text().isEmpty() && w.toolbarAutomation->size()==w.browseButton->size());
        CHECK(w.toolbarAutomation->accessibleName()=="Create automation clip");
        CHECK(rail->rect().contains(bounds(w.toolbarAutomation)) &&
              bounds(w.views[int(View::Mixer)]).right()<bounds(w.toolbarAutomation).left());
        CHECK(rail->grab().save(dir+QString("/Header-%1.png").arg(width)));
    }
    CHECK(w.touchMenu->isVisible() && w.touchMenu->menu()->actions().contains(w.optionsMenu->menuAction()));
    CHECK(popup(0,true) && w.prefs.touch);
    w.stop();waitRead();reader.stop();
    CHECK(good && !w.sound.audioLoad().active && meter->toolTip().contains("idle"));
    w.resize(1440,900);w.applyPreferences(normal);w.newProject();pump();
    return 0;
}

int bankTest(Window& w,const QString& dir){
    auto blank=std::make_unique<Song>(Song::blank());
    CHECK(blank->trackCount()==0);
    w.load(*blank);
    w.changeView(View::Mixer);pump();
    auto* bank=w.findChild<QScrollArea*>("mixerBank");
    auto* master=w.findChild<QSlider*>("gain"+QString::number(Master));
    CHECK(bank && bank->isHidden() && master && master->isVisible());
    CHECK(w.findChild<QWidget*>("nextInsert")->isVisible());
    CHECK(w.grab().save(dir+"/Mixer-new-project.png"));
    auto many=std::make_unique<Song>(demo());
    for(int i=3;i<Master;++i){
        CHECK(many->activate(i));
        many->tracks[i].name=("Instrument "+std::to_string(i+1));
    }
    CHECK(many->trackCount()==Master && many->valid());
    w.load(*many);
    w.changeView(View::Mixer);pump();
    CHECK(bank->isVisible() && bank->horizontalScrollBar()->maximum()>0);
    const auto origin=master->mapTo(&w,QPoint(0,0));
    bank->horizontalScrollBar()->setValue(bank->horizontalScrollBar()->maximum());pump();
    CHECK(master->mapTo(&w,QPoint(0,0))==origin);
    auto* last=w.findChild<QWidget*>("bus"+QString::number(Master-1));
    CHECK(last && !last->visibleRegion().isEmpty());
    tap(last,last->rect().center());
    CHECK(w.mixer->selectedBus()==Master-1 && w.sound.monitor.focus==Master-1);
    CHECK(w.grab().save(dir+"/Mixer-bank.png"));
    auto* scope=w.findChild<QToolButton*>("showAnalysis");
    CHECK(scope && scope->isVisible());scope->click();pump();
    auto* choice=w.findChild<QComboBox*>("monitorBus");
    CHECK(choice && choice->count()==Master+1 && choice->currentData().toInt()==Master-1);
    return 0;
}
} // namespace

int chromeSmoke(const QString& dir){
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QScrollArea viewport;
    const auto samples=tmp.filePath("Samples");CHECK(QDir().mkpath(samples));
    auto owner=std::make_unique<Window>(true,tmp.filePath("prefs.json"),samples);
    auto& w=*owner;
    const QSize desktop(1440,900);
    w.resize(desktop);w.show();w.activateWindow();pump();
    if(w.size()!=desktop || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(desktop);w.show();viewport.show();viewport.activateWindow();pump();
    }
    CHECK(w.size()==desktop);
    CHECK(!w.status->isVisible() && w.layout()->indexOf(w.status)<0);
    CHECK(!w.findChild<QToolButton*>("view2") && w.undoAction && w.redoAction);
    CHECK(!w.findChild<QToolButton*>("openPreferences"));
    CHECK(w.optionsMenu->actions().size()==5 && w.optionsMenu->actions().first()->shortcut()==QKeySequence("Ctrl+,"));
    CHECK(w.menus->actions().at(2)==w.addMenu->menuAction());
    CHECK(w.menus->actions().at(3)==w.optionsMenu->menuAction());
    CHECK(w.browseButton->parentWidget()==w.views[int(View::Arrange)]->parentWidget());
    CHECK(w.browser->isVisible() && w.browseButton->isChecked() && w.body->indexOf(w.browser)==0);
    auto* rail=w.transport->parentWidget();
    for(auto button:rail->findChildren<QToolButton*>())if(auto b=dynamic_cast<Button*>(button)){
        CHECK(b->symbol!=G::Undo && b->symbol!=G::Redo && b->symbol!=G::Automation);
        CHECK(b->hardware && b->cursor().shape()==Qt::ArrowCursor);
    }
    CHECK(w.play->parentWidget()!=w.browseButton->parentWidget());
    CHECK(w.play->parentWidget()->objectName()=="transportBank");
    CHECK(w.browseButton->parentWidget()->objectName()=="editorBank");
    for(auto* group:{w.play->parentWidget(),w.browseButton->parentWidget()}){
        auto keys=group->findChildren<QToolButton*>(QString(),Qt::FindDirectChildrenOnly);
        CHECK(keys.size()==(group==w.play->parentWidget()?6:5));
        std::sort(keys.begin(),keys.end(),[](auto* a,auto* b){return a->x()<b->x();});
        for(int i=1;i<keys.size();++i)
            CHECK(keys[i-1]->geometry().right()+1==keys[i]->x());
    }
    const auto box=w.body->geometry();
    w.status->setText("Temporary feedback");pump();
    CHECK(w.status->isVisible() && w.body->geometry()==box);
    CHECK(w.status->testAttribute(Qt::WA_TransparentForMouseEvents) && w.rect().contains(w.status->geometry()));
    w.status->setText("");pump();
    CHECK(!w.status->isVisible());
    for(int width:{820,940,1024,1100,1440}){
        w.resize(width,720);pump();
        CHECK(w.width()==width);
        CHECK(w.touchMenu->isVisible()!=w.menus->isVisible());
        for(auto b:rail->findChildren<QToolButton*>()){
            if(!dynamic_cast<Button*>(b) || !b->isVisible())continue;
            const auto center=b->mapTo(rail,b->rect().center());
            CHECK(rail->childAt(center)==b && rail->rect().contains(QRect(b->mapTo(rail,QPoint()),b->size())));
        }
    }
    w.resize(desktop);pump();
    CHECK(w.grab().save(dir+"/Startup.png"));
    CHECK(tempoTest(w,dir)==0);
    CHECK(menuTest(w,dir)==0);
    CHECK(soundRailTest(w,dir)==0);
    auto* mode=w.views[int(View::Mixer)];
    const auto up=mode->grab().toImage();
    sendMouse(mode,mode->rect().center(),QEvent::MouseButtonPress);pump();
    CHECK(mode->isDown() && mode->grab().toImage()!=up);
    CHECK(rail->grab().save(dir+"/Toolbar-press.png"));
    sendMouse(mode,mode->rect().center(),QEvent::MouseButtonRelease);pump();
    CHECK(mode->isChecked() && mode->grab().toImage()!=up);
    CHECK(w.mode==View::Mixer);
    CHECK(bankTest(w,dir)==0);
    w.load(demo());
    w.changeView(View::Mixer);pump();
    auto* rack=dynamic_cast<DeviceRack*>(w.findChild<QWidget*>("deviceRack"));
    auto* list=dynamic_cast<InsertList*>(w.findChild<QWidget*>("insertList"));
    auto* add=w.findChild<QAbstractButton*>("nextInsert");
    auto* output=w.findChild<QSlider*>("gain"+QString::number(Master));
    auto* monitor=w.findChild<QWidget*>("emptyMasterMonitor");
    CHECK(rack && list && add && output && monitor);
    CHECK(rack->selectedBus()==Master && add->isVisible() && list->isVisible() && monitor->isVisible());
    CHECK(output->isVisible() && output->cursor().shape()==Qt::SizeVerCursor);
    auto& fx=w.song.rack.bus[Master];
    CHECK(!fx.count && w.sound.start());
    std::array<float,1024> audio{};
    for(int i=0;i<78;++i){w.sound.pull(audio.data(),512);if(i%3==2)w.refresh();}
    w.refresh();pump();
    CHECK(w.mixer->peak(Master,0)>0 && w.mixer->peak(Master,1)>0);
    CHECK(w.grab().save(dir+"/Master-first-slot.png"));
    w.stop();pump();
    auto addDelay=[&]{
        if(!add->isVisible() || !add->isEnabled())return false;
        if(fx.count<2){
            w.activateWindow();add->setFocus(Qt::TabFocusReason);pump();
            if(!add->hasFocus())return false;
            key(*add,fx.count?Qt::Key_Enter:Qt::Key_Return);
        }else tap(add,add->rect().center());
        pump();
        if(!workflow::selectMixerTool("delay"))return false;
        w.window()->activateWindow();w.setFocus();pump();
        return !QApplication::activeModalWidget();
    };
    for(int i=1;i<=10;++i){
        CHECK(add->text()==QString("%1").arg(i,2,10,QChar('0')));
        CHECK(addDelay() && fx.count==i && rack->selectedInsert()==i);
        CHECK(output->isVisible() && !rack->findChild<QWidget*>("devicePower"));
        CHECK(w.effectEditors.isEmpty());
        if(i==1)CHECK(monitor->isVisible());
    }
    list->setFocus(Qt::TabFocusReason);pump();CHECK(list->hasFocus());
    key(*list,Qt::Key_Return);pump();
    CHECK(!QApplication::activeModalWidget() && rack->selectedInsert()==10 && fx.count==10);
    auto* masterDelay=workflow::effectDialog(w,Master,10);
    CHECK(masterDelay && masterDelay->findChild<QWidget*>("devicePower")->isVisible());
    masterDelay->close();pump();w.window()->activateWindow();list->setFocus();pump();
    auto point=[&](int id,InsertList::Part part){return list->bounds(id,part).center();};
    CHECK(add->text()=="11" && !list->bounds(7,InsertList::Power).isEmpty());
    auto power=point(7,InsertList::Power);
    sendMouse(list,power,QEvent::MouseButtonPress);pump();
    CHECK(fx.find(7)->enabled());
    sendMouse(list,point(7,InsertList::Name),QEvent::MouseButtonRelease);pump();
    CHECK(fx.find(7)->enabled());
    tap(list,power);
    CHECK(!fx.find(7)->enabled() && fx.find(8)->enabled());
    auto mix=point(8,InsertList::Mix);
    drag(list,mix,mix+QPoint(0,70));CHECK(fx.find(8)->mix==30);
    drag(list,point(10,InsertList::Grip),point(8,InsertList::Grip));pump();
    CHECK(fx.index(10)==7 && fx.index(8)==8 && !fx.find(7)->enabled() && fx.find(8)->mix==30);
    key(w,Qt::Key_Z,Qt::ControlModifier);CHECK(fx.index(10)==9);
    key(w,Qt::Key_Y,Qt::ControlModifier);CHECK(fx.index(10)==7);
    const auto project=tmp.filePath("master.ayaori");
    CHECK(w.saveAs(project));
    auto saved=std::make_unique<Song>(w.song);
    w.load(demo());w.openFile(project);pump();
    CHECK(w.song==*saved && w.song.rack.bus[Master].count==10);
    w.changeView(View::Mixer);pump();
    CHECK(!list->bounds(10,InsertList::Name).isEmpty());
    tap(list,point(10,InsertList::Name));pump();
    CHECK(rack->selectedInsert()==10 && workflow::effectDialog(w,Master,10));
    w.window()->activateWindow();list->setFocus();pump();
    // Compare the actual Studio output to the same source with no inserts.
    // These are sink reads, not a second render pretending to be playback.
    auto dry=std::make_unique<Plan>(compile(demo()));
    auto wet=std::make_unique<devices::Stream>(w.song);
    std::array<float,1024> clean{},reference{};
    int modified=0;
    w.seek(0);
    CHECK(w.sound.start());
    for(int block=0;block<104;++block){
        w.sound.pull(audio.data(),512);
        render(*dry,block*512,512,clean.data());
        wet->render(block*512,512,reference.data());
        CHECK(audio==reference);
        for(int i=0;i<1024;++i){
            CHECK(std::isfinite(audio[i]));
            modified+=std::abs(clean[i]-audio[i])>.0001f;
        }
        if(block%3==2)w.refresh();
    }
    w.refresh();pump();
    CHECK(modified>Rate/10 && w.mixer->peak(Master,0)>0 && w.mixer->peak(Master,1)>0);
    std::printf("Master output: %d / %d samples changed compared with dry demo\n",modified,104*1024);
    CHECK(w.grab().save(dir+"/Master-10-delay.png"));
    w.stop();
    const auto normal=w.prefs;
    auto options=normal;
    options.theme=Theme::Midnight;
    options.accent=Accent::Mint;
    w.applyPreferences(options);pump();
    CHECK(w.grab().save(dir+"/Master-midnight.png"));
    CHECK(devices::ui::rackAccent()==QColor("#7cd9b6"));
    const auto tint=list->grab().toImage();
    const auto selectedY=list->bounds(10,InsertList::Power).center().y();
    CHECK(tint.pixelColor(qRound(tint.devicePixelRatio()),qRound(selectedY*tint.devicePixelRatio()))==QColor("#7cd9b6"));
    w.applyPreferences(normal);pump();
    CHECK(w.song==*saved);
    // Entering an inspector from a narrow window must not lose the master.
    w.resize(820,570);pump();
    auto* masterKey=w.findChild<QWidget*>("bus"+QString::number(Master));
    CHECK(masterKey && masterKey->isVisible());
    tap(masterKey,masterKey->rect().center());pump();
    CHECK(output->isVisible() && add->isVisible() && rack->isVisible());
    CHECK(!list->bounds(rack->selectedInsert(),InsertList::Name).isEmpty());
    CHECK(w.grab().save(dir+"/Master-compact.png"));
    w.resize(desktop);pump();
    for(int i=11;i<=devices::MaxFx;++i)CHECK(addDelay() && fx.count==i);
    CHECK(!add->isVisible() && fx.full());
    // Compact mode hides the menu bar, not its keyboard shortcuts.
    w.resize(820,570);pump();
    CHECK(w.touchMenu->isVisible() && w.menus->isHidden());
    key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(add->isVisible() && add->text()=="16");
    key(w,Qt::Key_Y,Qt::ControlModifier);
    CHECK(fx.full());
    key(w,Qt::Key_F6);
    CHECK(w.mode==View::Arrange);
    key(w,Qt::Key_F9);
    CHECK(w.mode==View::Mixer);
    std::puts("Hardware keys, compact toolbar, transient notices, Master slots 1-16, drag, independent bypass/Mix, Ctrl+Z/Y and saved project verified");
    return 0;
}
} // namespace ui
