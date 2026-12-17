// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include "src/devices/native_fields.hpp"
#include "browser.hpp"
#include "library.hpp"
#include <QCheckBox>
#include <QMessageBox>
#include <QMenu>
#include <QTabBar>
#include <QTabWidget>
#include <QKeyEvent>
#include "export.hpp"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QComboBox>
#include <QThread>
#include <QTemporaryDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QPointer>
#include <cmath>
#include <numbers>
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#include <string_view>
#include <QScreen>
#include <QProcess>
#include <cstdio>
#endif

namespace ui {
namespace {
template<class Ready>
void waitFor(Ready ready,const char* failure,int timeout=22000){
    QElapsedTimer clock;clock.start();
    while(!ready()&&clock.elapsed()<timeout){
        QApplication::processEvents();QThread::msleep(8);
    }
    if(!ready())throw std::runtime_error(failure);
}
QDialog* activePicker(bool effects=false){
    QApplication::processEvents();
    auto* picker=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if(!picker||picker->objectName()!=(effects?"fxCatalog":"instrumentCatalog"))
        throw std::runtime_error("Expected a shared device picker, not a path dialog");
    return picker;
}
#ifdef _WIN32
// Only for the opted-in packaged smoke with the pinned Dexed 1.1.1.
// The separate worker owns this window. Click the actual JUCE control;
// never synthesize VST callbacks or interact with the host parameter list.
enum class DexedClick { Mono, Cart, Fallback };
struct DexedProbe {
    const char* phase="waiting for the parameter dialog";
    QElapsedTimer clock,visible,hover;
    QImage before;
    int changed=0,range=0;
    HWND editor=nullptr;
    bool placed=false,placementFailed=false;
    DWORD worker=0;
    POINT cursor{};
    void trace(const char* label)const{
        std::fprintf(stderr,"Dexed CI +%lld ms: %s; frame range=%d, changed=%d/4096\n",
                     static_cast<long long>(clock.elapsed()),label,range,changed);
        std::fflush(stderr);
    }
};
bool clickDexed(DexedClick button,DexedProbe& probe,QDialog& dialog){
    if(probe.placementFailed)return false;
    probe.phase="waiting for this dialog's worker";
    const auto* process=dialog.findChild<QProcess*>();
    if(!process || process->state()!=QProcess::Running)return false;
    const auto top=FindWindowW(nullptr,L"Capture one control · Ayaori");
    if(!top || !IsWindowVisible(top))return false;
    DWORD pid=0;GetWindowThreadProcessId(top,&pid);
    if(!pid || pid==GetCurrentProcessId() || pid!=process->processId())return false;
    probe.phase="waiting for the JUCE child";
    HWND plugin=nullptr;
    EnumChildWindows(top,[](HWND child,LPARAM data)->BOOL{
        wchar_t name[128]{};
        RECT logical{};
        if(GetClassNameW(child,name,128)>0 && std::wstring_view(name).starts_with(L"JUCE") &&
           IsWindowVisible(child) && GetClientRect(child,&logical) &&
           logical.right>=600 && logical.bottom>=400){
            *reinterpret_cast<HWND*>(data)=child;
            return FALSE;
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&plugin));
    if(!plugin)return false;
    RECT rect{};if(!GetClientRect(plugin,&rect))return false;
    DWORD pluginPid=0;GetWindowThreadProcessId(plugin,&pluginPid);
    if(pluginPid!=pid)return false;
    // The HWND becomes visible while the worker is still attaching the
    // editor and before its first paint or its gesture listener is armed.
    if(probe.editor!=plugin || probe.worker!=pid){
        if(button==DexedClick::Fallback)return false; // must be the same view
        probe.editor=plugin;probe.worker=pid;probe.visible.start();
        probe.placed=false;
        probe.hover.invalidate();probe.trace("verified native child");
    }
    probe.phase="waiting for the editor to settle";
    if(probe.visible.elapsed()<800)return false;
    const bool runner=qEnvironmentVariable("GITHUB_ACTIONS")=="true" &&
                      qEnvironmentVariable("RUNNER_OS")=="Windows";
    if(runner && !probe.placed){
        // Only in the opted-in CI test, and only this verified worker. A fixed
        // size editor can put its bottom edge under the taskbar on a small VM.
        // Fit the toolbar and entire client, never crop or scale the evidence.
        auto* screen=QGuiApplication::primaryScreen();
        probe.phase="no 1x primary screen";
        if(!screen || screen->devicePixelRatio()!=1)return false;
        const auto area=screen->availableGeometry().intersected(screen->geometry());
        POINT host{},origin{};RECT frame{},outer{};
        probe.phase="invalid worker geometry";
        if(!ClientToScreen(top,&host) || !ClientToScreen(plugin,&origin) ||
           !GetWindowRect(top,&frame) || !GetClientRect(top,&outer))return false;
        const QRect panel(host.x,host.y,outer.right,origin.y-host.y+rect.bottom);
        const QRect child(origin.x,origin.y,rect.right,rect.bottom);
        if(!panel.contains(child) || origin.y-host.y<18)return false;
        const bool move=!area.contains(panel) || GetForegroundWindow()!=top;
        probe.placed=true;
        std::fprintf(stderr,"Dexed CI: work=%dx%d toolbar+editor=%dx%d child=%dx%d reposition=%d\n",
                     area.width(),area.height(),panel.width(),panel.height(),child.width(),child.height(),int(move));
        std::fflush(stderr);
        if(move){
            probe.phase="editor and toolbar exceed the work area";
            if(panel.width()>area.width() || panel.height()>area.height()){
                probe.placementFailed=true;return false;
            }
            const auto delta=area.center()-panel.center();
            probe.phase="worker placement failed";
            if(!SetWindowPos(top,HWND_TOP,frame.left+delta.x(),frame.top+delta.y(),0,0,
                             SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_ASYNCWINDOWPOS)){
                probe.placementFailed=true;return false;
            }
            probe.visible.restart();
            return false; // re-check the actual window on a subsequent tick
        }
    }
    if(button!=DexedClick::Mono){
        // Only the verified child, only in memory. A blank pre-paint frame
        // or a flashing meter is not evidence that CART opened the overlay.
        auto* screen=QGuiApplication::primaryScreen();
        probe.phase="waiting for a painted Dexed frame";
        if(!screen)return false;
        QImage sample;
        if(runner){
            // JUCE can present via the compositor while GetDC(child) is blank.
            // Synthetic CI only: read the exact on-screen client of this worker,
            // never a whole desktop. Require unchanged, unobstructed bounds.
            probe.phase="DPI or client coordinate conversion failed";
            POINT origin{};
            if(screen->devicePixelRatio()!=1 || !ClientToScreen(plugin,&origin))return false;
            const auto bounds=screen->geometry();
            const QRect client(origin.x,origin.y,rect.right,rect.bottom);
            probe.phase="Dexed client outside the primary screen";
            if(!bounds.contains(client))return false;
            const auto visible=[&]{
                DWORD owner=0;POINT here{};RECT now{};
                GetWindowThreadProcessId(plugin,&owner);
                probe.phase="Dexed worker, ownership, visibility or bounds changed";
                if(owner!=pid || !IsChild(top,plugin) || !IsWindowVisible(plugin) ||
                   !GetClientRect(plugin,&now) || !EqualRect(&rect,&now) ||
                   !ClientToScreen(plugin,&here) || here.x!=origin.x || here.y!=origin.y)return false;
                for(int y:{1,client.height()/2,client.height()-2})
                    for(int x:{1,client.width()/2,client.width()-2}){
                        const auto hit=WindowFromPoint({origin.x+x,origin.y+y});
                        if(hit!=plugin && !IsChild(plugin,hit)){
                            probe.phase=hit?"Dexed client occluded":"WindowFromPoint returned no window";
                            return false;
                        }
                    }
                return true;
            };
            if(!visible())return false;
            const auto offset=client.topLeft()-bounds.topLeft();
            sample=screen->grabWindow(0,offset.x(),offset.y(),client.width(),client.height()).toImage();
            probe.phase=sample.isNull()?"screen capture unavailable":"unexpected screen capture size";
            if(sample.size()!=client.size() || !visible())return false;
            probe.phase="waiting for a painted composited Dexed frame";
        }else sample=screen->grabWindow(WId(plugin)).toImage();
        if(sample.isNull())return false;
        sample=sample.scaled(64,64,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        int darkest=255,lightest=0;
        probe.changed=0;
        for(int y=0;y<64;++y)for(int x=0;x<64;++x){
            const auto b=sample.pixel(x,y);
            darkest=qMin(darkest,qGray(b));lightest=qMax(lightest,qGray(b));
            if(!probe.before.isNull()){
                const auto a=probe.before.pixel(x,y);
                if(std::abs(qRed(a)-qRed(b))+std::abs(qGreen(a)-qGreen(b))+std::abs(qBlue(a)-qBlue(b))>48)
                    ++probe.changed;
            }
        }
        probe.range=lightest-darkest;
        if(probe.range<32)return false;
        if(button==DexedClick::Cart)probe.before=sample;
        else{
            probe.phase="waiting for the CART overlay";
            if(probe.before.isNull() || probe.changed<205)return false;
        }
    }
    probe.phase="waiting for an unobstructed control";
    // Dexed v1.1.1: PluginEditor global panel (2,436), GlobalEditor
    // mono control (249,65,48,26) on an 866 logical pixel editor.
    // CART occupies (3,111,50,30) in the same panel. The host
    // fallback button is on the right of the only row above the child.
    POINT point{};
    if(button==DexedClick::Fallback){
        POINT nativeTop{};RECT outer{};
        if(!ClientToScreen(plugin,&nativeTop) || !GetClientRect(top,&outer) ||
           !ScreenToClient(top,&nativeTop) || nativeTop.y<18 || outer.right<600)return false;
        point={outer.right-MulDiv(75,rect.right,866),nativeTop.y/2};
        if(!ClientToScreen(top,&point))return false;
        const auto hit=WindowFromPoint(point);
        if(hit!=top && (!IsChild(top,hit) || hit==plugin || IsChild(plugin,hit)))return false;
    }else{
        const bool mono=button==DexedClick::Mono;
        point={MulDiv(mono?275:30,rect.right,866),MulDiv(mono?514:562,rect.right,866)};
        if(!ClientToScreen(plugin,&point))return false;
        const auto hit=WindowFromPoint(point);
        if(hit!=plugin && !IsChild(plugin,hit))return false;
    }
    // Give the native message loop a separate move/hover turn. Recheck
    // geometry and ownership on the next tick before dispatching one click.
    POINT actual{};
    probe.phase="no access to the input desktop cursor";
    if(!GetCursorPos(&actual))return false;
    probe.phase="waiting for cursor at control";
    if(!probe.hover.isValid() || probe.cursor.x!=point.x || probe.cursor.y!=point.y ||
       actual.x!=point.x || actual.y!=point.y){
        if(!SetCursorPos(point.x,point.y)){probe.phase="SetCursorPos failed";return false;}
        probe.cursor=point;probe.hover.start();
        return false;
    }
    if(probe.hover.elapsed()<120)return false;
    probe.phase="sending native pointer input";
    INPUT mouse[2]{};
    mouse[0].type=mouse[1].type=INPUT_MOUSE;
    mouse[0].mi.dwFlags=MOUSEEVENTF_LEFTDOWN;
    mouse[1].mi.dwFlags=MOUSEEVENTF_LEFTUP;
    if(SendInput(2,mouse,sizeof(INPUT))!=2)return false;
    probe.trace(button==DexedClick::Cart?"clicked CART":
                button==DexedClick::Mono?"clicked Mono":"clicked Use parameter list");
    probe.phase=button==DexedClick::Cart?"waiting for CART":
                button==DexedClick::Mono?"waiting for a Mono gesture":"waiting for the parameter list";
    probe.hover.invalidate();
    return true;
}
#endif

// Offscreen tests exercise the parameter-list fallback. A separately
// opted-in Windows run must take the native editor path.
void captureVst(Window& w,const QDir& out,bool fx,const QString& name,double amount,bool stepped,bool checkFallback=false){
    const auto pristine=std::make_unique<Song>(w.song);
    bool done=false,valid=false;
    bool toolbar=true;
    QElapsedTimer awaitingArm;
#ifdef _WIN32
    const bool native=!fx && qEnvironmentVariableIntValue("AYAORI_QA_NATIVE_DEXED")==1;
    toolbar=!native;
    bool armed=false,clicked=false,fallbackClicked=false;
    QElapsedTimer held;
    DexedProbe probe;
    if(native)probe.clock.start();
    QPointer<QDialog> nativeDialog;
#endif
    QTimer driver;
    QObject::connect(&driver,&QTimer::timeout,&w,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
#ifdef _WIN32
        if(native){
            // waitFor() cannot time out while Parameters::exec() runs its
            // nested event loop. Fail this diagnostic there, with evidence.
            if(probe.clock.elapsed()>=18000){
                probe.trace(probe.phase);
                std::fprintf(stderr,"Dexed CI timeout: %s; armed=%d clicked=%d fallback=%d\n",
                             checkFallback?"CART":"Mono",int(armed),int(clicked),int(fallbackClicked));
                std::fflush(stderr);
                driver.stop();done=true;valid=false;
                if(nativeDialog)nativeDialog->reject();
                else if(dialog && dialog->objectName()=="vstParameters")dialog->reject();
                return;
            }
            if(armed){
                if(nativeDialog && !nativeDialog->isVisible()){
                    valid=clicked && nativeDialog->result()==QDialog::Accepted;
                    done=true;driver.stop();return;
                }
                if(!nativeDialog)return;
                if(!clicked){
                    clicked=clickDexed(checkFallback?DexedClick::Cart:DexedClick::Mono,probe,*nativeDialog);
                    if(clicked)held.start();
                }else if(checkFallback && !fallbackClicked && held.elapsed()>=650){
                    fallbackClicked=clickDexed(DexedClick::Fallback,probe,*nativeDialog);
                }else if(checkFallback && fallbackClicked && nativeDialog){
                    auto* hint=nativeDialog->findChild<QLabel*>("captureHint");
                    auto* list=nativeDialog->findChild<QListWidget*>();
                    if(hint && hint->text().startsWith("Use the list") && list &&
                       list->isVisible() && list->findItems("Mono Mode",Qt::MatchExactly).size()==1){
                        // Listing a control isn't a gesture and the CART click
                        // must not have created an envelope or altered state.
                        driver.stop();nativeDialog->reject();
                        done=true;valid=true;
                    }
                }
                return;
            }
            if(!dialog || dialog->objectName()!="vstParameters")return;
            auto* arm=dialog->findChild<QAbstractButton*>("captureArm");
            if(!arm || !arm->isEnabled()){done=true;driver.stop();return;}
            nativeDialog=dialog;armed=true;
            probe.trace(checkFallback?"arming for CART":"arming for Mono");
            QObject::connect(dialog,&QDialog::finished,&driver,[&](int result){
                valid=!checkFallback && clicked && result==QDialog::Accepted;
                done=true;driver.stop();
            });
            arm->click();
            return;
        }
#endif
        if(!dialog || dialog->objectName()!="vstParameters")return;
        auto* arm=dialog->findChild<QAbstractButton*>("captureArm");
        if(toolbar && arm && arm->isEnabled() && !arm->isChecked()){
            if(!awaitingArm.isValid())awaitingArm.start();
            if(awaitingArm.elapsed()<1500)return;
            driver.stop();done=true;dialog->reject();return;
        }
        driver.stop();done=true;
        auto* list=dialog->findChild<QListWidget*>();
        auto* value=dialog->findChild<QDoubleSpinBox*>();
        auto* search=dialog->findChild<QLineEdit*>();
        auto* hint=dialog->findChild<QLabel*>("captureHint");
        if(!arm || !list || !value || !search || !hint || !arm->isEnabled()){
            dialog->reject();return;
        }
        search->setText(name);
        const auto items=list->findItems(name,Qt::MatchExactly);
        if(items.size()!=1){dialog->reject();return;}
        list->setCurrentItem(items.front());
        if(!toolbar)arm->click();
        QApplication::processEvents();
        if(!arm->isChecked()){dialog->reject();return;}
        key(*dialog,Qt::Key_Escape);
        if(arm->isChecked() || !dialog->isVisible()){dialog->reject();return;}
        arm->click();QApplication::processEvents();
        if(!arm->isChecked() || !value->isEnabled() ||
           (QApplication::platformName()=="offscreen" && !hint->text().startsWith("Use the list")) ||
           !dialog->grab().save(out.filePath(fx?"capture-effect.png":"capture-instrument.png"))){
            dialog->reject();return;
        }
        // Selecting another row is not a gesture. A real switch step
        // or one text entry must accept without an extra confirmation.
        value->setFocus();
        if(stepped)key(*value,Qt::Key_Up);
        else{
            value->selectAll();
            for(auto ch:QString::number(amount)){
                QKeyEvent e(QEvent::KeyPress,ch.unicode(),Qt::NoModifier,QString(ch));
                QApplication::sendEvent(value,&e);
            }
            key(*value,Qt::Key_Return);
        }
        valid=dialog->result()==QDialog::Accepted;
        if(!valid)dialog->reject();
    });
    driver.start(25);
    if(toolbar){
        if(fx){w.changeView(View::Mixer);w.mixer->inspect(2);}
        else {w.changeView(View::Arrange);w.select(2,0);}
        w.activateWindow();w.setFocus();QApplication::processEvents();
        tap(w.toolbarAutomation,w.toolbarAutomation->rect().center());
    }else if(fx){
        w.changeView(View::Mixer);w.mixer->inspect(2);QApplication::processEvents();
        auto* options=w.mixer->findChild<QAbstractButton*>("vstMixer");
        if(!options || !options->isVisible())throw std::runtime_error("No VST3 insert options");
        options->click();QApplication::processEvents();
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        auto* act=menu?menu->findChild<QAction*>("vstFxParameters"):nullptr;
        if(!act || !act->isEnabled())throw std::runtime_error("Missing effect automation entry point");
        menu->setActiveAction(act);key(*menu,Qt::Key_Return);
    }else{
        w.resize(1440,900);w.activateWindow();w.setFocus();QApplication::processEvents();
        auto* menu=w.projectMenu;
        const auto button=w.menus->actionGeometry(menu->menuAction());
        if(w.menus->isVisible() && !button.isEmpty() && w.menus->rect().contains(button)){
            tap(w.menus,button.center());
        }else if(w.touchMenu->isVisible()){
            // A native runner can fold the toolbar at its effective desktop
            // size. Follow the same Project action through the compact menu.
            auto* compact=w.touchMenu->menu();
            compact->popup(w.touchMenu->mapToGlobal(QPoint(0,w.touchMenu->height())));
            QApplication::processEvents();
            if(QApplication::activePopupWidget()!=compact ||
               !compact->actions().contains(menu->menuAction()))
                throw std::runtime_error("Project key missing from the compact toolbar");
            compact->setActiveAction(menu->menuAction());
            key(*compact,Qt::Key_Right);
        }else{
            throw std::runtime_error("Project key outside both desktop toolbar layouts");
        }
        auto* vst=menu->findChild<QMenu*>("vstMenu");
        if(w.track!=2 || QApplication::activePopupWidget()!=menu || !vst)
            throw std::runtime_error("No Project menu for the selected VST3 instrument");
        menu->setActiveAction(vst->menuAction());key(*menu,Qt::Key_Right);
        QAction* action=nullptr;
        for(auto* candidate:vst->actions())
            if(candidate->text()=="Instrument parameters…")action=candidate;
        if(!action || !action->isEnabled() || !vst->isVisible())
            throw std::runtime_error("Missing instrument automation entry point");
        vst->setActiveAction(action);key(*vst,Qt::Key_Return);
    }
    waitFor([&]{return done;},"Capture window did not appear");
    if(checkFallback){
        if(!valid || w.song!=*pristine)throw std::runtime_error("Native Dexed CART did not permit parameter-list fallback without edits");
        std::puts("Dexed native editor: CART produced no clip; real fallback button restored the parameter list.");
        std::fflush(stdout);
        return;
    }
    if(!valid || w.mode!=View::Arrange || w.song.automation.size()!=pristine->automation.size()+1 ||
       w.song.tracks!=pristine->tracks)throw std::runtime_error("Capture changed patch, made extra clips or did not finish");
#ifdef _WIN32
    if(native)std::puts("Dexed native editor: real Mono button click produced one accepted host gesture.");
#endif
    const auto& c=w.song.automation.back();
    if(c.lane!=2 || c.first!=0 || c.target.key.bus()!=2 || c.info.name!=name.toStdString() ||
       c.target.key.device!=(fx?DeviceKind::VstInsert:DeviceKind::VstInstrument) ||
       c.keys.front().hold!=stepped || c.keys.front().value!=c.info.encode(amount))
        throw std::runtime_error("Captured lane points at wrong control");
}
void configureSources(Window& w,QDialog& picker,const QString& module,const QString& effect){
    bool configured=false;
    QObject guard;
    QTimer::singleShot(0,&guard,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto* tabs=dialog->findChild<QTabWidget*>("preferencesTabs");
        auto* input=dialog->findChild<QLineEdit*>("rootPath");
        auto* add=dialog->findChild<QPushButton*>("addRoot");
        auto* apply=dialog->findChild<QPushButton*>("scanRoots");
        auto* system=dialog->findChild<QCheckBox*>("systemVst3");
        if(!tabs||!input||!add||!apply||!system||tabs->currentWidget()->objectName()!="librarySettings"){
            dialog->reject();return;
        }
        system->setChecked(false);
        for(const auto& file:{module,effect})if(!file.isEmpty()){
            input->setText(QFileInfo(file).absoluteDir().canonicalPath());
            add->click();
        }
        configured=true;apply->click();
    });
    auto* gear=picker.findChild<QToolButton*>("editCatalog");
    if(!gear)throw std::runtime_error("No folder settings from the instrument picker");
    gear->click();
    waitFor([&]{return !w.library->scanning();},"VST3 folder scan did not finish");
    if(!configured || w.prefs.folders.systemVst3 || w.prefs!=readPreferences(w.settingsPath)
       || !w.trustedVst.isEmpty() || !picker.isVisible() || w.history.canUndo())
        throw std::runtime_error("Scanning modified the song, granted trust or lost the picker");
}
void selectVst(QWidget& owner,const QString& module,bool load,const QString& screenshot={}){
    auto* tab=owner.findChild<QToolButton*>("vstFilter");
    auto* query=owner.findChild<QLineEdit*>("catalogSearch");
    auto* list=owner.findChild<QListView*>("catalogResults");
    auto* apply=owner.findChild<QPushButton*>("catalogApply");
    if(!tab||!query||!list||!apply||!tab->isVisible())throw std::runtime_error("No VST3 filter");
    if(!tab->isChecked())tab->click();
    auto* scope=owner.findChild<QComboBox*>("catalogFilter");
    if(!scope||scope->currentText()=="VST3"||!tab->isChecked())
        throw std::runtime_error("Category and VST3 format filters must be independent");
    const auto path=QFileInfo(module).canonicalFilePath();
    const auto key="file:"+Folders::identity(path);
    query->setText("no_such_instrument_or_fx_738291");
    if(list->model()->rowCount() ||
       (owner.findChild<QPushButton*>("legacyVst") && owner.findChild<QPushButton*>("legacyVst")->isVisible()))
        throw std::runtime_error("Nonmatching VST3 entries leaked through search");
    query->setText(QFileInfo(module).completeBaseName());
    QModelIndex matching;
    for(int row=0;row<list->model()->rowCount();++row){
        auto index=list->model()->index(row,0);
        const auto candidate=index.data(Qt::UserRole).toString();
        if(candidate==key||candidate.startsWith(key+":")){matching=index;break;}
    }
    QMenu* unclassified=nullptr;
    QAction* explicitChoice=nullptr;
    if(matching.isValid()){
        list->setCurrentIndex(matching);list->setFocus();
        QApplication::processEvents();
        if(!apply->isEnabled() || !list->isVisible())throw std::runtime_error("VST3 shown as inventory only");
    }else{
        // ADelay and other pre-moduleinfo packages have no safe declared
        // role. They are never ordinary results in both fixed-role lists.
        auto* button=owner.findChild<QPushButton*>("legacyVst");
        if(!button || !button->isVisible())throw std::runtime_error("No unclassified VST3 action");
        button->click();QApplication::processEvents();
        unclassified=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!unclassified || unclassified->objectName()!="unclassifiedMenu")
            throw std::runtime_error("No unclassified VST3 menu");
        for(auto* item:unclassified->actions())if(item->data().toString()==key)explicitChoice=item;
        if(!explicitChoice)throw std::runtime_error("VST3 fixture neither typed nor available on request");
    }
    if(!screenshot.isEmpty()&&!owner.grab().save(screenshot))throw std::runtime_error("Could not capture VST picker");
    bool prompted=false;
    QObject guard;
    QTimer::singleShot(0,&guard,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto* prompt=qobject_cast<QMessageBox*>(dialog);
        if(!prompt||prompt->objectName()!="vstTrust"||!prompt->informativeText().contains(QDir::toNativeSeparators(path))
           ||prompt->defaultButton()!=prompt->button(QMessageBox::Cancel)){dialog->reject();return;}
        prompted=true;
        prompt->button(load?QMessageBox::Yes:QMessageBox::Cancel)->click();
    });
    QKeyEvent keyPress(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    if(explicitChoice){unclassified->hide();explicitChoice->trigger();}
    else if(auto* swap=owner.findChild<QPushButton*>("catalogReplace");swap && swap->isVisible())swap->click();
    else QApplication::sendEvent(list,&keyPress);
    QApplication::processEvents();
    if(!prompted||QApplication::activeModalWidget())
        throw std::runtime_error("Expected one explicit, cancel-by-default VST3 confirmation");
}
void pickerWorkflow(Window& w,const QDir& out,const QString& module,const QString& effect){
    w.resize(1240,740);w.show();w.activateWindow();w.load(Song::blank());
    QApplication::processEvents();
    if(!w.addInstrument())throw std::runtime_error("New instrument track not available");
    auto* picker=activePicker();
    configureSources(w,*picker,module,effect);
    selectVst(*picker,module,false,out.filePath("add-instrument-vst3.png"));
    if(w.song!=Song::blank()||w.history.canUndo()||!w.trustedVst.isEmpty())
        throw std::runtime_error("Cancelled plug-in left a phantom track or approval");
    if(!w.addInstrument())throw std::runtime_error("No available slot after Cancel");
    selectVst(*activePicker(),module,true);
    waitFor([&]{return bool(w.vstSnapshot()[0]);},"Could not bind from Add Instrument");
    if(!w.song.tracks[0].active || !w.song.tracks[0].external.binding || w.song.tracks[0].name.empty())
        throw std::runtime_error("VST3 did not activate and name the first track");
    {
        const auto previous=std::make_unique<Song>(w.song),saved=std::make_unique<Song>(w.saved);
        const auto rendered=w.vstSnapshot()[0];
        auto* replace=w.findChild<QAction*>("vstChangeSource");
        if(!replace)throw std::runtime_error("No VST3 source action");
        replace->trigger();
        selectVst(*activePicker(),module,false);
        if(w.song!=*previous || w.saved!=*saved || w.track!=0 || w.vstSnapshot()[0]!=rendered)
            throw std::runtime_error("Declining a replacement lost the original instrument");
    }
    w.undo();
    if(w.song!=Song::blank())throw std::runtime_error("One undo did not remove the entire new track");
    w.undo(true);
    waitFor([&]{return bool(w.vstSnapshot()[0]);},"Redo lost the approved instrument");
    std::cout<<"Preferences → Add Instrument → VST3: cancel, approve, create, undo and redo verified\n";
}
void restartWorkflow(const Window& previous,const QDir& out,const QString& project,
                     const QString& module,const QString& effect){
    QFile file(project);
    if(!file.open(QIODevice::ReadOnly)||file.readAll().contains(QFileInfo(module).canonicalFilePath().toUtf8()))
        throw std::runtime_error("Project must never act as a plug-in path registry");
    auto next=std::make_unique<Window>(true,previous.settingsPath,out.path());
    auto& w=*next;
    w.show();w.activateWindow();w.openFile(project);
    waitFor([&]{return !w.library->scanning();},"Saved plugin folders failed to rescan");
    if(w.song!=previous.song || !w.trustedVst.isEmpty() || !w.vstSlots[2].selectedBundle.isEmpty()
        || w.vstSnapshot()[2] || w.vstWetSnapshot()[2] || w.vstSlots[2].rendering)
        throw std::runtime_error("Restart changed the song or granted silent trust");
    if(!w.browser->isVisible())w.toggleBrowser();
    auto* tabs=w.browser->findChild<QTabBar*>("browserPages");
    auto* recover=w.browser->findChild<QPushButton*>("relinkVst");
    if(!tabs||!recover)throw std::runtime_error("No recovery control in the sidebar");
    tabs->setCurrentIndex(1);
    if(w.track!=0 || recover->isVisible())throw std::runtime_error("Restart displayed a different track's missing instrument");
    w.select(2,0);
    if(!recover->isVisible())throw std::runtime_error("Unlinked instrument has no recovery control");
    recover->click();
    auto* picker=activePicker();
    auto* vst=picker->findChild<QToolButton*>("vstFilter");
    if(!vst || !vst->isChecked() || vst->isEnabled())throw std::runtime_error("Relink is not restricted to VST3");
    selectVst(*picker,module,true);
    waitFor([&]{return bool(w.vstSnapshot()[2]);},"Relink did not restore the saved patch");
    if(w.song!=previous.song||w.history.canUndo()||w.vstSnapshot()[2]->pcm!=previous.vstSnapshot()[2]->pcm)
        throw std::runtime_error("Relink changed the saved instrument or its sound");
    if(!effect.isEmpty()){
        if(w.vstWetSnapshot()[2]||!w.vstFxSlots[2].selectedBundle.isEmpty())
            throw std::runtime_error("Approving one instrument approved its effect too");
        if(!recover->isVisible())throw std::runtime_error("Missing insert lost its recovery control");
        recover->click();selectVst(*activePicker(true),effect,true);
        waitFor([&]{return bool(w.vstWetSnapshot()[2]);},"No relinked effect stem");
        if(w.song!=previous.song||w.history.canUndo()||w.vstWetSnapshot()[2]->pcm!=previous.vstWetSnapshot()[2]->pcm)
            throw std::runtime_error("Relink changed the saved insert or its sound");
    }
    if(!recover->isHidden())throw std::runtime_error("Relink stayed visible after all modules were restored");
    std::cout<<"Restart: roots retained, trust reset; explicit relink restored the identical stems without edits\n";
}
void highTrackWorkflow(Window& w,const QString& module,const QString& effect){
    if constexpr(devices::Master<=3)return;
    const int last=devices::Master-1;
    auto source=std::make_unique<Song>(Song::blank());
    for(int t=0;t<last;++t)if(!source->activate(t))throw std::runtime_error("Could not prepare occupied tracks");
    w.load(*source);
    if(!w.addInstrument())throw std::runtime_error("Last instrument slot inaccessible");
    selectVst(*activePicker(),module,true);
    waitFor([&]{return bool(w.vstSnapshot()[last]);},"No VST3 on the final instrument track");
    if(!w.song.tracks[last].active || !w.song.tracks[last].external.binding || w.track!=last || w.freeTrack()!=-1)
        throw std::runtime_error("Last instrument attached on the wrong bus");
    w.edit([&]{w.song.tracks[last].clips[0].notes.push_back({w.song.nextId++,0,PPQ,60,104});});
    waitFor([&]{return bool(w.vstSnapshot()[last]);},"Note edit did not render on the final track");
    const auto dry=w.vstSnapshot()[last];
    if(std::none_of(dry->pcm.begin(),dry->pcm.end(),[](auto n){return std::abs(int(n))>100;}))
        throw std::runtime_error("No sound on last VST3 track");
    if(!effect.isEmpty()){
        w.picker(true,last);selectVst(*activePicker(true),effect,true);
        waitFor([&]{return bool(w.vstWetSnapshot()[last]);},"Last-track effect failed to render");
        const auto wet=w.vstWetSnapshot()[last];
        if(wet->pcm==dry->pcm||std::none_of(wet->pcm.begin(),wet->pcm.end(),[](auto n){return n!=0;}))
            throw std::runtime_error("The last-track insert was not audible");
    }
    // Extending a different instrument must invalidate the old stems even
    // when the external track itself has not changed. Undo must revive them.
    const auto wet=w.vstWetSnapshot()[last];
    w.edit([&]{
        w.song.tracks[0].placements[1].first=128*4*PPQ;
        w.song.tracks[0].clips[1].notes.push_back({w.song.nextId++,0,PPQ,60,104});
    });
    if(w.song.endTick()!=132*4*PPQ || w.vstSnapshot()[last] || w.vstWetSnapshot()[last] ||
       !w.song.tracks[last].external.binding || w.vstSlots[last].rendering ||
       w.vstFxSlots[last].rendering || !w.status->text().contains("30 s"))
        throw std::runtime_error("Long arrangement reused a stale VST3 stem, lost the binding, or hid the limit");
    w.undo();
    if(w.vstSnapshot()[last]!=dry || w.vstWetSnapshot()[last]!=wet)
        throw std::runtime_error("Undo did not restore the original dry and wet VST3 stems");
    if(!effect.isEmpty())w.undo();
    w.undo();w.undo();
    if(w.song!=*source||w.vstSnapshot()[last]||w.vstWetSnapshot()[last])
        throw std::runtime_error("Last slot undo damaged a neighboring track");
    std::cout<<"Track "<<last+1<<": new instrument, note"<<(effect.isEmpty()?"":", insert")
             <<" and undo preserved all neighboring tracks\n";
}
}
int vstSmoke(const QString& dir,const QString& module,const QString& effect) try {
    QDir parent(dir);
    if(!parent.exists() && !QDir().mkpath(dir))throw std::runtime_error("Need a writable smoke directory");
    QTemporaryDir run(parent.filePath("trial-XXXXXX"));
    if(!run.isValid())throw std::runtime_error("Could not isolate this smoke run");
    run.setAutoRemove(false);
    QDir out(run.path());
    auto session=std::make_unique<Window>(true,out.filePath("smoke.ini"),dir);
    auto& w=*session;
    pickerWorkflow(w,out,module,effect);
    Song score;score.tracks[0].mute=score.tracks[1].mute=true;
    score.tracks[2].clips[0].notes.push_back({score.nextId++,0,2*PPQ,60,104});
    score.tracks[2].clips[0].notes.push_back({score.nextId++,0,2*PPQ,67,104});
    score.tracks[2].clips[1].notes.push_back({score.nextId++,0,PPQ,67,89});
    w.load(score);
    auto wait=[&]{
        QElapsedTimer clock;clock.start();
        while(!w.vstSnapshot()[2] && clock.elapsed()<22000){
            QApplication::processEvents();QThread::msleep(8);
        }
        if(!w.vstSnapshot()[2])throw std::runtime_error("No independently rendered track reached Studio");
    };
    w.select(2,0);
    if(!w.browser->isVisible())w.toggleBrowser();
    auto* tabs=w.browser->findChild<QTabBar*>("browserPages");
    if(!tabs)throw std::runtime_error("Missing plug-in browser tab");
    tabs->setCurrentIndex(1);
    selectVst(*w.browser,module,true,out.filePath("browser-vst3.png"));wait();
    if(!w.song.tracks[2].external.binding || w.song.tracks[2].clips!=score.tracks[2].clips)
        throw std::runtime_error("VST3 attach changed MIDI or missed binding");
    const auto project=out.filePath("album.ayaori");
    if(!w.saveAs(project))throw std::runtime_error("Could not save VST3 project");
    // ADelay starts at one second. A one-second capture could otherwise
    // "verify" a dead wet path by merely turning the dry signal down.
    const int seconds=effect.isEmpty()?1:2;
    const auto collect=[&]{
        w.sound.stop(); if(!w.sound.start())throw std::runtime_error("Studio Play did not start");
        const int frames=seconds*Rate;
        std::vector<float> playback(2*frames);
        for(int p=0;p<frames;p+=256)w.sound.pull(playback.data()+p*2,std::min(256,frames-p));
        w.sound.stop();
        return playback;
    };
    auto energy=[](const auto& audio,double hz){
        double sine=0,cosine=0;
        for(int i=8000;i<32000;++i){
            const double angle=2*std::numbers::pi*hz*i/48000.;
            const double window=.5-.5*std::cos(2*std::numbers::pi*(i-8000)/23999.);
            const double x=window*audio[2*i];
            sine+=x*std::sin(angle);cosine+=x*std::cos(angle);
        }
        return std::hypot(sine,cosine);
    };
    const auto poly=collect();
    {
        const auto pristine=std::make_unique<Song>(w.song);
#ifdef _WIN32
        if(qEnvironmentVariableIntValue("AYAORI_QA_NATIVE_DEXED")==1)
            captureVst(w,out,false,"Mono Mode",100,true,true);
#endif
        captureVst(w,out,false,"Mono Mode",100,true);wait();
        const auto automated=collect();
        if(energy(poly,391.995)<1. || energy(automated,391.995)>.02*energy(poly,391.995) ||
           energy(automated,261.626)<.5*energy(poly,261.626))
            throw std::runtime_error("Captured Mono did not reach Dexed's note allocator");
        w.undo();wait();
        if(*pristine!=w.song || collect()!=poly)throw std::runtime_error("Mono did not undo in one operation");
        std::puts("Dexed: captured a discrete Mono Mode envelope, no preset write, one Undo.");
    }
    liveSmoke(w,run.path());
    if(collect()!=poly)throw std::runtime_error("Live input changed the cached arrangement");
    w.keyAction->trigger();
    if(!w.roll->armed())throw std::runtime_error("Could not arm monitor for patch change");
    const auto old=w.song.tracks[2].external;
    QTimer driver;bool changed=false;
    QObject::connect(&driver,&QTimer::timeout,&w,[&]{
        for(auto* dialog:w.findChildren<QDialog*>()){
            if(!dialog->isVisible() || dialog->windowTitle()!="VST3 parameters")continue;
            auto* search=dialog->findChild<QLineEdit*>();auto* list=dialog->findChild<QListWidget*>();
            auto* value=dialog->findChild<QDoubleSpinBox*>();auto* box=dialog->findChild<QDialogButtonBox*>();
            if(!search || !list || !value || !box){dialog->reject();return;}
            search->setText("Mono Mode");
            auto items=list->findItems("Mono Mode",Qt::MatchExactly);
            if(items.size()!=1){dialog->reject();return;}
            list->setCurrentItem(items.front());value->setValue(100);
            changed=true;driver.stop();box->button(QDialogButtonBox::Ok)->click();return;
        }
    });
    driver.start(25);w.editVst();
    QElapsedTimer settle;settle.start();
    while((!changed || w.song.tracks[2].external==old) && settle.elapsed()<22000) {
        QApplication::processEvents();QThread::msleep(8);
    }
    if(!changed || w.song.tracks[2].external==old)throw std::runtime_error("Mono control was not applied");
    wait();
    if(!w.roll->armed() || w.roll->keys.binding!=w.song.tracks[2].external.binding)
        throw std::runtime_error("Live processor kept stale state after parameter change");
    std::vector<float> liveMono;
    if(!w.sound.liveKeys.note(60,104) || !w.sound.liveKeys.note(67,104))
        throw std::runtime_error("No live notes accepted after parameter change");
    settle.restart();
    while(liveMono.size()<2*32000 && settle.elapsed()<8000){
        QApplication::processEvents();
        std::array<float,512> frame{};
        w.sound.pull(frame.data(),256);
        if(std::any_of(frame.begin(),frame.end(),[](float v){return std::abs(v)>.00001f;}))
            liveMono.insert(liveMono.end(),frame.begin(),frame.end());
        QThread::msleep(3);
    }
    if(liveMono.size()<2*32000)throw std::runtime_error("Live patch change was silent");
    w.stop();
    auto played=collect();
    if(energy(poly,391.995)<1. || energy(played,391.995)>.02*energy(poly,391.995) ||
       energy(played,261.626)<.5*energy(poly,261.626))
        throw std::runtime_error("Mono changed the UI but not the expected audio pitches");
    if(energy(liveMono,391.995)>.02*energy(poly,391.995) || energy(liveMono,261.626)<.5*energy(poly,261.626))
        throw std::runtime_error("Live patch did not adopt updated Mono state");
    std::cout<<"Live parameter change reloaded Dexed Mono, old patch and held notes discarded\n";
    if(!w.saveAs(project))throw std::runtime_error("Updated VST3 state could not be saved");
    if(std::none_of(played.begin(),played.end(),[](float s){return std::abs(s)>0.01f;}))
        throw std::runtime_error("Studio playback was silent");
    w.load(Song{}); w.openFile(project); wait();
    auto reopened=collect();
    double signal=0,error=0,drift=0;
    for(size_t i=0;i<played.size();++i){
        const double difference=played[i]-reopened[i];
        drift=std::max(drift,std::abs(difference));signal+=double(played[i])*played[i];error+=difference*difference;
    }
    if(signal<=0 || error/signal>1e-6)throw std::runtime_error("State/output drift after reopening");
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=seconds*2*PPQ;
    auto wav=pathOf(out.filePath("reopened.wav"));
    exportSong(w.song,wav,spec,nullptr,w.vstSnapshot());
    auto audio=readWav(wav);
    if(!audio || audio->pcm.size()!=reopened.size())throw std::runtime_error("Wrong export frame count");
    for(size_t i=0;i<reopened.size();++i)if(std::abs(audio->pcm[i]-quantize(reopened[i]))>1)
        throw std::runtime_error("Playback/export mismatch");
    if(!effect.isEmpty()){
        w.picker(true,2);
        selectVst(*activePicker(true),effect,true,out.filePath("add-fx-vst3.png"));
        auto waitFx=[&]{
            QElapsedTimer clock;clock.start();
            while(!w.vstWetSnapshot()[2] && clock.elapsed()<24000){
                QApplication::processEvents();QThread::msleep(8);
            }
            if(!w.vstWetSnapshot()[2])throw std::runtime_error("No independent effect output reached Studio");
        };
        waitFx();
        const auto wet=collect();
        if(wet==reopened)throw std::runtime_error("External insert passed only dry audio");
        if(std::none_of(wet.begin(),wet.end(),[](float s){return std::abs(s)>.0001f;}))
            throw std::runtime_error("External insert produced no wet audio");
        if(QFileInfo(effect).completeBaseName().compare("adelay",Qt::CaseInsensitive)==0){
            double cross=0,dryPower=0,wetPower=0,leading=0;
            for(int i=0;i<2*Rate;++i){
                const double dry=reopened[i],echo=wet[i+2*Rate];
                cross+=dry*echo;dryPower+=dry*dry;wetPower+=echo*echo;
                leading+=double(wet[i])*wet[i];
            }
            const auto corr=cross/std::sqrt(dryPower*wetPower);
            if(!(wetPower>0&&corr>.999&&leading<wetPower*1.e-6))
                throw std::runtime_error("ADelay did not reproduce the dry input one second later");
            std::cout<<"ADelay: delayed by "<<Rate<<" frames, dry/echo correlation="<<corr<<'\n';
            const auto prior=std::make_unique<Song>(w.song);
            const auto cached=w.vstWetSnapshot()[2];
            if(!w.placeAutomation(controlTarget(devices::stripKey(devices::Master,devices::Native::Pan)),-1,0,PPQ)
               || w.vstWetSnapshot()[2]!=cached)
                throw std::runtime_error("Master automation invalidated unrelated VST3 print");
            w.undo();
            if(w.song!=*prior || w.vstWetSnapshot()[2]!=cached)
                throw std::runtime_error("Master Undo changed VST3 print");
            captureVst(w,out,true,"Delay",25,false);waitFx();
            const auto shorter=collect();
            double diff=0,power=0;
            for(int i=0;i<Rate;++i){
                const double error=shorter[i+Rate/2]-reopened[i];
                diff+=error*error;power+=double(reopened[i])*reopened[i];
            }
            if(!(power>0 && diff<1.e-4*power))throw std::runtime_error("ADelay 0.25 s did not reach effect input");
            w.undo();waitFx();
            if(w.song!=*prior || collect()!=wet)throw std::runtime_error("ADelay capture did not undo in one step");
            w.undo(true);waitFx();
            const auto changed=out.filePath("automated.ayaori");
            if(!w.saveAs(changed))throw std::runtime_error("Could not save ADelay capture");
            w.load(Song{});w.openFile(changed);wait();waitFx();
            if(collect()!=shorter)throw std::runtime_error("ADelay envelope not restored");
            const auto file=pathOf(out.filePath("automated.wav"));
            exportSong(w.song,file,spec,nullptr,w.vstSnapshot(),w.vstWetSnapshot());
            const auto audio=readWav(file);
            if(!audio || audio->pcm.size()!=shorter.size())throw std::runtime_error("Wrong automated export length");
            for(size_t n=0;n<shorter.size();++n)if(std::abs(audio->pcm[n]-quantize(shorter[n]))>1)
                throw std::runtime_error("ADelay automation playback/export mismatch");
            w.load(Song{});w.openFile(project);wait();
            // The original project was saved before the insert was attached.
            w.load(*prior);wait();waitFx();
            std::puts("ADelay: captured from Mixer, 0.25 s, undo/redo, save/reopen, playback vs WAV.");
        }
        w.edit([&]{w.song.tracks[2].externalFx.mix=50;});
        const auto half=collect();
        for(size_t i=0;i<wet.size();++i)
            if(std::abs(half[i]-(wet[i]+reopened[i])*.5f)>1.e-6f)
                throw std::runtime_error("External effect Mix is not a dry/wet blend");
        w.edit([&]{w.song.tracks[2].externalFx.bypass=true;});
        if(collect()!=reopened)throw std::runtime_error("External bypass changed dry samples");
        w.edit([&]{w.song.tracks[2].externalFx.bypass=false;});
        if(!w.saveAs(project))throw std::runtime_error("VST3 effect could not be saved");
        w.load(Song{});w.openFile(project);wait();waitFx();
        const auto recalled=collect();
        double error=0,signal=0;
        for(size_t i=0;i<half.size();++i){
            const auto delta=half[i]-recalled[i];
            error+=double(delta)*delta;signal+=double(half[i])*half[i];
        }
        if(signal<=0 || error/signal>1.e-6 || w.song.tracks[2].externalFx.mix!=50)
            throw std::runtime_error("VST3 effect not restored");
        auto effectWav=pathOf(out.filePath("with-insert.wav"));
        exportSong(w.song,effectWav,spec,nullptr,w.vstSnapshot(),w.vstWetSnapshot());
        auto bounced=readWav(effectWav);
        if(!bounced || bounced->pcm.size()!=recalled.size())throw std::runtime_error("Invalid effect export length");
        for(size_t i=0;i<recalled.size();++i)if(std::abs(bounced->pcm[i]-quantize(recalled[i]))>1)
            throw std::runtime_error("External insert playback/export mismatch");
        std::cout << "Studio VST3 effect: Mix 50%, exact bypass, save/reopen, playback/export agreement\n";
    }
    restartWorkflow(w,out,project,module,effect);
    highTrackWorkflow(w,module,effect);
    std::cout << "Studio VST3: Attach, Play, edit Mono, save, reopen and WAV; peak drift=" << drift << '\n';
    return 0;
} catch(const std::exception& e){std::cerr << "VST3 smoke: " << e.what() << '\n';return 1;}
}
