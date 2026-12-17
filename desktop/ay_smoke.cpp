// SPDX-License-Identifier: GPL-3.0-only
// Test driver: --smoke-ayplug DIR /absolute/Example.ayplug id DSP-SHA [EDITOR-SHA]
// Never select the first library on a machine. Each test uses only an exact
// build and a disposable copy in a dedicated per-run directory.
#include "ay_host.hpp"
#include "update_service.hpp"
#include <QDirIterator>
#include "aypreset.hpp"
#include "../src/devices/factory_bank.hpp"
#include "window.hpp"
#include "selector.hpp"
#include <QMenu>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <QScreen>
#endif
#include <QContextMenuEvent>
#include "library.hpp"
#include "smoke_input.hpp"
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QComboBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSlider>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QThreadPool>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace ui {
namespace {
#define verify(x) do{if(!(x))throw std::runtime_error("AYPLUG workflow line "+std::to_string(__LINE__)+": " #x);}while(false)
void pump(){
    QApplication::processEvents();QApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);
}
template<class F> void waitFor(F ready){
    QElapsedTimer timer;timer.start();
    while(!ready() && timer.elapsed()<15000){pump();QThread::msleep(3);}
    pump();verify(ready());
}
QByteArray readFile(const QString& path){QFile f(path);verify(f.open(QIODevice::ReadOnly));return f.readAll();}
void button(QAbstractButton* b){verify(b && b->isVisible() && b->isEnabled());tap(b,b->rect().center());}
QDialog* modal(QString name){
    pump();auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    verify(d && d->objectName()==name);return d;
}
std::vector<float> play(Window& w,int count){
    w.stop();w.sound.loop(false);w.sound.seek(0);
    button(w.play);verify(w.sound.playing());
    std::vector<float> out(2*count);
    for(int i=0;i<count;i+=257)w.sound.pull(out.data()+2*i,std::min(257,count-i));
    w.stop();return out;
}
QString fingerprint(const std::vector<float>& audio){
    return QString::fromLatin1(QCryptographicHash::hash(QByteArrayView(
        reinterpret_cast<const char*>(audio.data()),qsizetype(audio.size()*sizeof(float))),
        QCryptographicHash::Sha256).toHex());
}
void pick(Window& w,const native::Package& pkg,QDir output){
    button(w.arrange->addTrack);
    auto* picker=modal("instrumentCatalog");
    auto* query=picker->findChild<QLineEdit*>("catalogSearch");
    auto* list=picker->findChild<QListView*>("catalogResults");
    auto* apply=picker->findChild<QPushButton*>("catalogApply");
    verify(query && list && apply);
    for(const auto& term:QStringList{"Ayaori","Piano","AYPLUG","VST3",pkg.pin.left(10)}){
        if(pkg.name.contains(term,Qt::CaseInsensitive))continue;
        query->setText(term);pump();
        verify(!list->model()->rowCount() && !apply->isEnabled());
    }
    query->setText(pkg.name.toUpper());pump();
    verify(list->model()->rowCount()==1);
    auto index=list->model()->index(0,0);
    tap(list->viewport(),list->visualRect(index).center());
    verify(apply->isEnabled() && apply->isVisible());
    verify(picker->grab().save(output.filePath("catalog.png")));
    button(apply);
}
QDialog* review(Window& w){
    pump();verify(!QApplication::activeModalWidget());
    auto* action=w.findChild<QAction*>("reviewAyInstall");
    verify(action && action->isEnabled());
    action->trigger();pump();
    auto* dialog=w.findChild<QDialog*>("ayTrust");
    verify(dialog && dialog->isVisible() && !dialog->isModal() && !QApplication::activeModalWidget());
    return dialog;
}
void allow(Window& w,const native::Package& pkg,bool grantEditor,bool remember){
    auto d=review(w);
    auto* info=d->findChild<QPlainTextEdit*>("ayPins");
    auto* save=d->findChild<QCheckBox*>("rememberAyBuild");
    auto* ui=d->findChild<QCheckBox*>("allowAyEditor");
    verify(info && save && ui && !save->isChecked() && !ui->isChecked());
    verify(info->toPlainText().contains(pkg.pin) && info->toPlainText().contains(QDir::toNativeSeparators(pkg.path)));
    if(grantEditor){
        verify(!pkg.editorPin.isEmpty() && info->toPlainText().contains(pkg.editorPin));ui->click();
    }
    if(remember)save->click();
    button(d->findChild<QPushButton*>("approveAyBuild"));pump();
}
void ready(Window& w){
    waitFor([&]{return !w.ay->waiting();});
    if(!w.ay->ready(0))std::fprintf(stderr,"Not ready: %s\n",qPrintable(w.status->text()));
    verify(w.ay->ready(0));
}
void stage(const native::Package& from,const QString& path,bool allowEditor){
    verify(QDir().mkpath(path));
    auto copy=[&](QString file){
        const auto dest=QDir(path).filePath(file);
        verify(QDir().mkpath(QFileInfo(dest).absolutePath()));
        verify(QFile::copy(QDir(from.path).filePath(file),dest));
    };
    copy("manifest.json");copy(from.module);
    if(allowEditor){copy("editor.json");copy(from.editor);if(!from.asset.isEmpty())copy(from.asset);}
}
void choose(QString path,QAbstractButton* action,QString filter={}){
    bool acted=false;QObject lifetime;
    QTimer::singleShot(0,&lifetime,[&]{
        auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        acted=filter.isEmpty() || dialog->nameFilters().contains(filter);
        if(path.isEmpty()){dialog->reject();return;}
        dialog->selectFile(path);static_cast<QDialog*>(dialog)->accept();
        if(dialog->isVisible())dialog->reject();
    });
    button(action);
    verify(acted);
}
int freshProcess(QDir root,const QString& id,const QString& pin,const QString& expected){
    // No implicit CLI execution grant. Require a caller-provided digest and
    // verify the only saved approval and binding match it before opening.
    const auto settings=root.filePath("options.json");
    auto approvals=QJsonDocument::fromJson(readFile(settings+".abi2.json")).array();
    verify(approvals.size()==1);
    auto approved=approvals.first().toObject();
    verify(approved["id"]==id && approved["sha256"]==pin && approved["editor"].toString().isEmpty());
    auto song=decode(readFile(root.filePath("test.ayaori")).toStdString());
    verify(song.tracks[0].ay.binding && song.tracks[0].ay.binding->id==id.toStdString() &&
           song.tracks[0].ay.binding->binarySha==pin.toStdString());
    auto owner=std::make_unique<Window>(true,settings,root.path());auto& w=*owner;
    w.show();pump();w.openFile(root.filePath("test.ayaori"));ready(w);verify(w.song==song);
    verify(fingerprint(play(w,Rate))==expected);
    // A real process restart must restore processor-only consent without
    // silently granting a declined companion, even on a second instance.
    Entry target;
    target.device=Device::Ayplug;target.role=Role::Instrument;
    target.location=approved["path"].toString();target.ayId=id;target.ayPin=pin;
    w.ay->attach(target,1);pump();
    verify(!QApplication::activeModalWidget());waitFor([&]{return w.ay->ready(1);});
    auto* generic=w.findChild<QDialog*>("ayParameters");
    verify(generic && generic->isVisible());
    // Byte-identical files at another path require separate authorization.
    auto current=native::inspect(target.location,id,pin);
    QTemporaryDir other;verify(other.isValid());
    target.location=other.filePath(QFileInfo(current.path).fileName());
    stage(current,target.location,!current.editor.isEmpty());
    w.ay->attach(target,2);review(w)->reject();pump();
    verify(!w.song.tracks[2].ay.binding);
    return 0;
}
// Forge 1.0.1 uses a Win32 top-level on Windows, not a QWidget. Match the
// actual companion in this process, never an unrelated foreground window.
struct PinnedEditorWindow {
    QPointer<QWidget> qt;
#ifdef Q_OS_WIN
    HWND native=nullptr;
#endif
    bool visible() const {
#ifdef Q_OS_WIN
        if(native)return IsWindow(native) && IsWindowVisible(native);
#endif
        return qt && qt->isVisible();
    }
    void close() const {
#ifdef Q_OS_WIN
        if(native){verify(visible());SendMessageW(native,WM_CLOSE,0,0);return;}
#endif
        verify(qt);qt->close();
    }
    bool capture(const QString& path) const {
#ifdef Q_OS_WIN
        if(native){
            verify(visible());UpdateWindow(native);
            auto* screen=QGuiApplication::primaryScreen();verify(screen);
            const auto frame=screen->grabWindow(reinterpret_cast<WId>(native)).toImage();
            if(frame.width()<320 || frame.height()<240)return false;
            int lo=255,hi=0;
            for(int y=frame.height()/4;y<3*frame.height()/4;y+=11)
                for(int x=frame.width()/4;x<3*frame.width()/4;x+=11){
                    const int gray=qGray(frame.pixel(x,y));lo=std::min(lo,gray);hi=std::max(hi,gray);
                }
            return hi-lo>=10 && frame.save(path);
        }
#endif
        return qt && qt->grab().save(path);
    }
};
PinnedEditorWindow findPinnedEditor(Window& studio,const QString& id){
    PinnedEditorWindow found;
#ifdef Q_OS_WIN
    if(id=="org.ayaori.blanc-forge"){
        for(HWND h=nullptr;(h=FindWindowExW(nullptr,h,L"Ayaori.BlancForge.Panel.1",L"Blanc Forge"))!=nullptr;){
            DWORD pid=0;GetWindowThreadProcessId(h,&pid);
            if(pid==GetCurrentProcessId() && IsWindowVisible(h)){found.native=h;break;}
        }
        return found;
    }
#else
    Q_UNUSED(id);
#endif
    auto* active=QApplication::activeWindow();
    if(active && active!=&studio)found.qt=active;
    return found;
}
int pinnedInstrument(QDir out,const QString& path,const QString& id,const QString& pin){
    verify(QDir().mkpath(out.path()));
    auto package=native::inspect(path,id,pin);
    verify(updates::verifiedPinnedPlugin(path,id,package.version));
    QTemporaryDir tmp;verify(tmp.isValid());
    const QDir root(tmp.path());
    const QDir source(path);
    package.path=root.filePath("devices/"+QFileInfo(path).fileName());
    verify(QDir().mkpath(package.path));
    QDirIterator files(path,QDir::NoDotAndDotDot|QDir::AllEntries|QDir::Hidden,QDirIterator::Subdirectories);
    while(files.hasNext()){
        const auto info=files.nextFileInfo();
        verify(!info.isSymLink() && !info.isJunction());
        const auto dest=QDir(package.path).filePath(source.relativeFilePath(info.filePath()));
        if(info.isDir())verify(QDir().mkpath(dest));
        else verify(QDir().mkpath(QFileInfo(dest).absolutePath()) && QFile::copy(info.filePath(),dest));
    }
    const auto prepare=[&](QString settings){
        auto w=std::make_unique<Window>(true,root.filePath(settings),root.path());
        w->resize(1440,900);w->show();w->activateWindow();pump();
        Folders folders;folders.systemVst3=false;
        verify(folders.add(Source::Plugins,root.filePath("devices"))==FolderResult::Added);
        w->library->scan(folders);
        waitFor([&]{return !w->library->scanning();});
        return w;
    };
    const auto noQuestion=[](Window& w){
        return !QApplication::activeModalWidget() && !w.findChild<QDialog*>("ayTrust");
    };
    const auto save=root.filePath("Pinned-studio.ayaori");
    {
        auto studio=prepare("studio.json");
        auto& w=*studio;
        verify(!QFileInfo::exists(w.settingsPath+".abi2.json"));
        pick(w,package,out);ready(w);
        verify(w.song.tracks[0].ay.binding && noQuestion(w));
        const auto grants=QJsonDocument::fromJson(readFile(w.settingsPath+".abi2.json")).array();
        verify(grants.size()==1 && grants.first().toObject()["verifiedRelease"].toBool());
        PinnedEditorWindow panel;
        waitFor([&]{panel=findPinnedEditor(w,id);return panel.visible();});
        panel.close();pump();verify(!panel.visible());w.ay->open(0);pump();
        verify(panel.visible() && noQuestion(w));
        verify(panel.capture(out.filePath("Pinned-first-open.png")));
        if(id=="org.ayaori.blanc-forge"){
            panel.close();pump();verify(!panel.visible());w.changeView(View::Piano);pump();
            auto& roll=*w.roll;
            for(const auto pitch:{36,38,42,46}){
                const auto row=roll.noteRect({0,0,Step,pitch,0});
                verify(roll.gridRect().contains(row.center()));
                const QPoint key(14,row.center().y());
                verify(roll.pitchAt(key)==pitch && roll.hoverText(key).contains(" · "));
                sendMouse(&roll,key,QEvent::MouseButtonPress);
                std::array<float,512> audio{};w.sound.pull(audio.data(),256);
                verify(std::any_of(audio.begin(),audio.end(),[](float s){return std::abs(s)>0.00001f;}));
                sendMouse(&roll,key,QEvent::MouseButtonRelease);
                w.stop();
            }
            verify(w.clip().notes.empty() && w.grab().save(out.filePath("Blanc-Forge-keys.png")));
            const auto initial=w.prefs;const auto initialSize=w.size();
            auto touch=initial;touch.touch=true;w.applyPreferences(touch);w.resize(820,512);pump();
            bool menuFit=false;
            w.activateWindow();pump();
            verify(roll.viewKey->isVisible() && roll.viewKey->isEnabled() &&
                   roll.childAt(roll.viewKey->geometry().center())==roll.viewKey);
            QTimer::singleShot(0,roll.viewKey,[&]{
                auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if(!menu){std::fprintf(stderr,"Blanc Forge: no popup after tapping the Piano Roll view key\n");return;}
                auto* names=menu->findChild<QAction*>("drumNames");
                auto* last=menu->findChild<QAction*>("laneToggle");
                const auto usable=[&](QAction* a){return a && a->isVisible() && a->isEnabled() &&
                    !menu->actionGeometry(a).isEmpty() && menu->rect().contains(menu->actionGeometry(a));};
                std::fprintf(stderr,"Blanc Forge: View %dx%d, names=%d checked=%d, last=%d\n",menu->width(),menu->height(),
                             int(usable(names)),int(names && names->isChecked()),int(usable(last)));
                menuFit=menu->grab().save(out.filePath("Drum-view-menu-touch.png")) && menu==roll.viewKey->menu() &&
                    menu->height()<=512 && usable(names) && usable(last) && names->isChecked();
                if(menuFit){menu->setActiveAction(names);key(*menu,Qt::Key_Return);}
                if(menu->isVisible())menu->close();
            });
            button(roll.viewKey);
            verify(menuFit && !roll.viewKey->menu()->isVisible() && roll.property("hideDrumNoteNames").toBool());
            w.applyPreferences(initial);w.resize(initialSize);pump();
            std::puts("Blanc Forge: clean install, four named keys produce PCM; touch View fits at 820x512, labels toggle.");
        }
        verify(w.saveAs(save));
    }
    {
        auto reopened=prepare("studio.json");
        reopened->openFile(save);ready(*reopened);
        reopened->ay->open(0);pump();
        waitFor([&]{return findPinnedEditor(*reopened,id).visible();});verify(noQuestion(*reopened));
    }
    // Real package, original DSP/editor, unchanged canonical path. A single
    // extra file is enough to remove catalog provenance. A forged receipt
    // must not change that, and normal opening must not start a picker.
    QFile marker(QDir(package.path).filePath("unrecognized.txt"));
    verify(marker.open(QIODevice::NewOnly|QIODevice::WriteOnly) && marker.write("local edit")==10);marker.close();
    QFile fake(QDir(package.path).filePath(".ayaori-install.json"));
    if(!QFileInfo::exists(fake.fileName())){
        verify(fake.open(QIODevice::NewOnly|QIODevice::WriteOnly)
            && fake.write(R"({"schema":1,"id":"official","archive":"not authorization"})")>0);
        fake.close();
    }
    verify(!updates::verifiedPinnedPlugin(package.path,id,package.version));
    {
        auto clean=prepare("clean.json");
        pick(*clean,package,out);pump();
        verify(noQuestion(*clean) && !clean->song.tracks[0].ay.binding && !clean->history.canUndo());
        verify(!QFileInfo::exists(clean->settingsPath+".abi2.json"));
    }
    {
        // Old catalog grant must not survive the changed tree.
        auto saved=prepare("studio.json");
        saved->load(readSong(pathOf(save)));pump();
        verify(saved->ay->missing(0));
        saved->ay->open(0);pump();verify(noQuestion(*saved) && saved->ay->missing(0));
    }
    std::printf("Pinned %s: first picker, close/reopen, restart and stale/forged receipt blocked without prompts.\n",qPrintable(package.name));
    return 0;
}
} // namespace
// Reproduce switching from an open native companion to a non-companion
// editor with official packages. Only user-supplied paths and catalog pins
// may be loaded: project metadata cannot select executable code.
int captureSelectionSmoke(QDir out,const QString& forgePath,const QString& forgePin,
                          const QString& kinuPath,const QString& kinuPin){
    verify(QDir().mkpath(out.path()));
    const auto forge=native::inspect(forgePath,"org.ayaori.blanc-forge",forgePin);
    const auto kinu=native::inspect(kinuPath,"org.ayaori.kinu",kinuPin);
    for(const auto& p:{forge,kinu})verify(updates::verifiedPinnedPlugin(p.path,p.id,p.version));
    QTemporaryDir root;verify(root.isValid());
    auto owner=std::make_unique<Window>(true,root.filePath("studio.json"),root.path());
    auto& w=*owner;w.resize(1440,900);w.show();pump();
    Folders folders;folders.systemVst3=false;
    verify(folders.add(Source::Plugins,QFileInfo(forge.path).absolutePath())==FolderResult::Added);
    if(QFileInfo(kinu.path).absolutePath()!=QFileInfo(forge.path).absolutePath())
        verify(folders.add(Source::Plugins,QFileInfo(kinu.path).absolutePath())==FolderResult::Added);
    w.library->scan(folders);waitFor([&]{return !w.library->scanning();});
    pick(w,forge,out);ready(w);
    pick(w,kinu,out);ready(w);verify(w.ay->ready(1));
    w.edit([&]{w.song.tracks[1].name="Short Stack";});
    w.changeView(View::Mixer);w.activateWindow();pump();
    auto channel=[&](int i){button(w.mixer->findChild<QAbstractButton*>("bus"+QString::number(i)));pump();};
    auto* label=w.findChild<QLabel*>("ayCaptureSource");verify(label);
    channel(0);verify(label->isVisible() && label->text().contains("Blanc Forge"));
    button(w.toolbarAutomation);pump();
    auto* forgeArm=w.findChild<QDialog*>("ayAutomation")->findChild<QAbstractButton*>("captureArm");
    verify(forgeArm && forgeArm->isChecked());
    w.activateWindow();channel(1);
    verify(!label->isVisible() && !forgeArm->isChecked() && w.mixer->selectedBus()==1);
    verify(w.grab().save(out.filePath("Short-Stack-no-drum-strip.png")));
    button(w.toolbarAutomation);pump();
    auto* dialog=w.findChild<QDialog*>("ayParameters");
    verify(dialog && dialog->isVisible() && dialog->windowTitle().contains("Short Stack") &&
           dialog->findChild<QAbstractButton*>("captureArm")->isChecked() && !label->isVisible());
    verify(dialog->grab().save(out.filePath("Short-Stack-target.png")));
    w.activateWindow();channel(devices::Master);verify(!label->isVisible());
    channel(0);verify(label->isVisible() && label->text().contains("Blanc Forge"));
    verify(w.grab().save(out.filePath("Blanc-Forge-target.png")));
    std::puts("Blanc Forge -> Short Stack (Kinu) -> Master -> Blanc Forge: active editor, cancel and top button passed.");
    return 0;
}
int aySmoke(const QStringList& args)try{
    if(args.size()==8 && args[2]=="--capture-selection")
        return captureSelectionSmoke(QDir(args[3]),args[4],args[5],args[6],args[7]);
    if(args.size()==7 && args[2]=="--pinned")return pinnedInstrument(QDir(args[3]),args[4],args[5],args[6]);
    if(args.size()==7 && args[2]=="--reopen")return freshProcess(QDir(args[3]),args[4],args[5],args[6]);
    verify((args.size()==6 || args.size()==7) && !args[2].isEmpty());
    const auto package=native::inspect(args[3],args[4],args[5]);
    const bool editor=args.size()==7;verify(!editor || (!package.editor.isEmpty() && package.editorPin==args[6]));
    verify(QDir().mkpath(args[2]));QDir out(args[2]);
    QTemporaryDir tmp(out.absoluteFilePath("private-XXXXXX"));verify(tmp.isValid());
    QDir root(tmp.filePath("Studio"));verify(QDir().mkpath(root.path()));auto installed=package;
    installed.path=root.filePath("Devices/"+QFileInfo(package.path).fileName());
    auto settings=root.filePath("options.json");
    auto session=std::make_unique<Window>(true,settings,root.path());
    auto& w=*session;w.resize(1440,900);w.show();w.activateWindow();pump();
    auto count=[&]{
        int found=0;
        for(int i=0;i<w.library->rowCount();++i)
            if(w.library->entry(i)->device==Device::Ayplug)++found;
        return found;
    };
    const auto empty=std::make_unique<Song>(w.song);verify(!count() && !w.song.tracks[0].active);
    stage(package,installed.path,editor);
    auto prefs=w.prefs;prefs.folders.add(Source::Plugins,root.filePath("Devices"));w.applyPreferences(prefs);
    waitFor([&]{return !w.library->scanning();});verify(count()==1);
    pick(w,installed,out);
    auto* trust=review(w);
    verify(trust->grab().save(out.filePath("trust.png")));
    button(trust->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel));pump();
    verify(w.song==*empty && !w.history.canUndo() && !QFileInfo::exists(settings+".abi2.json"));
    pick(w,installed,out);allow(w,installed,false,true);
    ready(w);
    verify(w.song.tracks[0].ay.binding && w.song.tracks[0].active && !w.song.tracks[1].active);
    verify(w.ay->preview(0,77,40,0.8f));w.stop();
    verify(QThreadPool::globalInstance()->waitForDone(8000));
    pump();verify(!w.sound.previewing());
    auto* generic=w.findChild<QDialog*>("ayParameters");
    verify(generic && generic->isVisible() && generic->isWindow() && generic->windowFlags().testFlag(Qt::WindowCloseButtonHint));
    w.ay->open(0);verify(w.findChildren<QDialog*>("ayParameters").size()==1);
    verify(generic->grab().save(out.filePath("parameters.png")));
    auto* value=generic->findChild<QDoubleSpinBox*>();verify(value && value->isEnabled());
    auto initial=w.song.tracks[0].ay;
    if(package.id=="org.ayaori.probe"){
        auto* arm=generic->findChild<QAbstractButton*>("captureArm");
        auto* choose=generic->findChild<QAbstractButton*>("captureList");
        auto* gate=generic->findChild<QComboBox*>("ayParam7002");
        auto* local=generic->findChild<QDoubleSpinBox*>("ayParam7003");
        verify(arm && choose && gate && local && !arm->isChecked());
        auto key=[](uint32_t id){return ControlKey::make(0,DeviceKind::AyInstrument,id);};
        const auto level=controlTarget(key(7001));
        const auto switchGate=controlTarget(key(7002),true);
        const auto pristine=std::make_unique<Song>(w.song);
        w.activateWindow();w.setFocus();pump();
        button(w.toolbarAutomation);pump();verify(arm->isChecked());
        value->editingFinished();pump();
        verify(arm->isChecked() && *pristine==w.song);
        verify(generic->grab().save(out.filePath("capture.png")));
        QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
        QApplication::sendEvent(generic,&esc);pump();
        verify(!arm->isChecked() && generic->isVisible());
        button(arm);
        local->setFocus();ui::key(*local,Qt::Key_Up);ready(w);
        verify(arm->isChecked() && !w.song.find(controlTarget(key(7003))));
        auto* hint=generic->findChild<QLabel*>("captureHint");
        verify(hint && hint->isVisible() && hint->text().startsWith("Not automatable"));
        verify(generic->grab().save(out.filePath("unsupported-control.png")));
        w.undo();ready(w);verify(w.song==*pristine);
        gate->setFocus();ui::key(*gate,Qt::Key_Up);ready(w);
        verify(!arm->isChecked() && w.song.find(switchGate) && !w.song.find(level));
        verify(w.song.find(switchGate)->keys.front().value==0 && w.song.tracks[0].ay==initial);
        w.undo();ready(w);verify(w.song==*pristine);
        button(arm);value->setValue(.75);value->editingFinished();pump();ready(w);
        verify(!arm->isChecked() && w.song.find(level) && w.song.find(level)->keys[0].value==750000000);
        verify(w.song.tracks[0].ay==initial);
        w.undo();ready(w);verify(w.song==*pristine);
        button(choose);pump();
        auto* candidates=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        verify(candidates && candidates->objectName()=="automationCandidates" && candidates->actions().size()==2);
        auto* selected=candidates->actions().front();
        verify(selected->data().toUInt()==7001);
        candidates->close();selected->trigger();pump();ready(w);
        verify(w.song.find(level) && w.song.find(level)->keys[0].value==250000000);
        w.undo();ready(w);verify(w.song==*pristine);
        // The text field, rather than the spin box itself, receives a
        // physical right-click in the centre of the numeric readout.
        auto* readout=value->findChild<QLineEdit*>();verify(readout && readout->isVisible());
        const auto pos=readout->rect().center();
        QContextMenuEvent context(QContextMenuEvent::Mouse,pos,readout->mapToGlobal(pos));
        QApplication::sendEvent(readout,&context);pump();
        auto* byControl=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        verify(byControl && byControl->objectName()=="parameterMenu" && byControl->actions().size()==1);
        auto* create=byControl->actions().front();
        verify(create->text()=="Create automation clip");
        create->trigger();byControl->close();pump();ready(w);
        verify(w.song.find(level) && w.song.find(level)->keys[0].value==250000000);
        w.undo();ready(w);verify(w.song==*pristine);
        button(arm);value->setValue(.5);value->editingFinished();
        generic->close();pump();verify(w.song==*pristine && !arm->isChecked());
        w.ay->open(0);pump();
        std::puts("AYPLUG capture: one-shot, Esc, no-op, unsupported, stepped change, menu and close.");
    }
    value->setValue(value->value()+value->singleStep()<=value->maximum()?
                    value->value()+value->singleStep():value->value()-value->singleStep());
    value->editingFinished();ready(w);verify(w.song.tracks[0].ay!=initial);
    auto edited=w.song.tracks[0].ay;
    w.undo(false);ready(w);verify(w.song.tracks[0].ay==initial);
    w.undo(true);ready(w);verify(w.song.tracks[0].ay==edited);
    generic->close();pump();verify(!generic->isVisible());
#ifndef Q_OS_WIN
    // Data-sensitive tests must never offer an automatic C: fallback.
    bool saved=false;
    QTimer::singleShot(0,&w,[&]{
        auto d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d)return;
        auto name=d->findChild<QLineEdit*>("presetName");auto buttons=d->findChild<QDialogButtonBox*>();
        if(!name||!buttons){d->reject();return;}
        name->setText("First");saved=true;buttons->button(QDialogButtonBox::Save)->click();
    });
    w.ay->savePreset(0);
    const auto patch=installed.path+".data/"+installed.id+"/Presets/First.aypreset";
    verify(saved && QFileInfo(patch).isFile() && readFile(patch).startsWith("AYP3"));
    w.undo(false);ready(w);verify(w.song.tracks[0].ay==initial);
    w.ay->loadPreset(0,patch);ready(w);verify(w.song.tracks[0].ay==edited);
    auto damaged=readFile(patch);damaged.back()^=1;
    QFile bad(root.filePath("bad.aypreset"));verify(bad.open(QIODevice::WriteOnly));
    verify(bad.write(damaged)==damaged.size());bad.close();
    w.ay->loadPreset(0,bad.fileName());verify(w.song.tracks[0].ay==edited);
#endif
    std::puts("AYPLUG scan, explicit consent, editor, preset and Undo passed");std::fflush(stdout);
    // Intentionally record the control note *after* the musical voice in
    // Piano Roll. They must be delivered in the opposite order at tick zero.
    w.changeView(View::Piano);pump();auto& r=*w.roll;
    auto cell=[&](int tick,int pitch){return r.noteRect({0,tick,Step,pitch,0}).center();};
    r.changeTool(Roll::Draw);r.bases[0]=38;w.sync();pump();
    if(package.id=="org.ayaori.probe"){
        auto unchanged=std::make_unique<Song>(w.song);
        auto pull=[&]{
            std::array<float,512> samples{};
            w.sound.pull(samples.data(),256);
            return std::any_of(samples.begin(),samples.end(),[](float v){return v!=0.f;});
        };
        // Hit the actual key gutter without waiting for QtConcurrent/UI events.
        auto point=QPoint(12,cell(0,40).y());
        sendMouse(&r,point,QEvent::MouseButtonPress);verify(pull());
        sendMouse(&r,point,QEvent::MouseButtonRelease);w.stop();verify(!pull());
        verify(w.keyAction->isEnabled());w.keyAction->trigger();verify(r.armed());
        QKeyEvent down(QEvent::KeyPress,Qt::Key_A,Qt::NoModifier);
        QKeyEvent up(QEvent::KeyRelease,Qt::Key_A,Qt::NoModifier);
        QApplication::sendEvent(&r,&down);verify(pull());
        QApplication::sendEvent(&r,&up);verify(!pull());
        QApplication::sendEvent(&r,&down);verify(pull());
        QFocusEvent lost(QEvent::FocusOut);
        QApplication::sendEvent(&r,&lost);verify(!pull());
        w.stop();verify(!r.armed() && !pull() && w.song==*unchanged);
        r.bases[0]=38;w.sync();pump();
    }
    tap(&r,cell(0,40));verify(w.clip().notes.size()==1 && w.clip().notes[0].pitch==40);
    ready(w);
    waitFor([&]{return w.sound.previewing();});w.sound.stopPreview();
    w.edit([&]{w.song.scaleRoot=0;w.song.scaleMode=1;w.song.scaleSnap=true;});
    r.bases[0]=12;w.sync();pump();
    const auto& binding=*w.song.tracks[0].ay.binding;
    if(package.id=="org.ayaori.probe" || package.id=="org.ayaori.noire-six")
        verify(binding.command(12) && binding.command(17) && binding.glide);
    if(binding.command(12) && binding.command(17)){
        tap(&r,cell(0,13));verify(w.clip().notes.size()==2 && w.clip().notes.back().pitch==13);
        verify(r.scale().nudge(13,12)==13 && r.scale().nearest(13)==13);
        for(int i=1;i<6;++i)tap(&r,cell(i*PPQ,12+((i+1)%6)));
        verify(w.clip().notes.size()==7);
        for(int i=0;i<6;++i)verify(w.clip().notes[i+1].pitch==12+((i+1)%6));
    }else if(package.id=="org.ayaori.blanc-forge"){
        // Unmapped and mapped percussion addresses must not be scale-snapped.
        verify(r.scale().nearest(13)==13 && r.scale().nearest(42)==42);
        tap(&r,cell(0,13));verify(w.clip().notes.size()==2 && w.clip().notes.back().pitch==13);
    }else{
        // Non-keyswitch pitched instruments quantize C#0 just like every other note.
        verify(!binding.command(13) && r.scale().nearest(13)!=13);
        const int snapped=r.scale().nearest(13);
        tap(&r,cell(0,13));verify(w.clip().notes.size()==2 && w.clip().notes.back().pitch==snapped);
    }
    verify(r.pitchName(12)=="C0" && r.pitchName(17)=="F0" && r.pitchName(40)=="E2");
    ready(w);verify(w.grab().save(out.filePath("commands.png")));
    // Keep the playable template empty: this is a separate two-note test.
    w.edit([&]{
        w.clip().notes.resize(2);w.clip().notes.front().length=4*PPQ;
        w.clip().notes.back().length=Step;
        w.song.cycle={PPQ,3*PPQ};w.song.scaleSnap=false;w.song.scaleMode=0;
    });
    verify(r.canGlide()==w.song.tracks[0].ay.binding->glide);
    if(r.canGlide()){
        r.bases[0]=35;r.selected=w.clip().notes.front().id;r.changeTool(Roll::Glide);w.sync();pump();
        verify(r.canGlide());
        drag(&r,cell(PPQ,42),cell(2*PPQ-Step,42),Qt::AltModifier);
        verify(w.clip().notes.front().slides.size()==1 && w.clip().notes.front().slides[0].pitch==42);
    }else verify(w.clip().notes.front().slides.empty());
    r.changeTool(Roll::Draw);ready(w);
    verify(w.grab().save(out.filePath("slide.png")));
    w.changeView(View::Arrange);pump();
    if(package.id=="org.ayaori.probe"){
        // Change the actual instrument halfway through the sustained note,
        // not at note-on. Save this scene for reopen, hash and export below.
        auto untreated=play(w,Rate);
        w.ay->open(0);pump();
        auto* panel=w.findChild<QDialog*>("ayParameters");
        verify(panel && panel->isVisible());
        button(panel->findChild<QAbstractButton*>("captureArm"));
        auto* gate=panel->findChild<QComboBox*>("ayParam7002");verify(gate);
        key(*gate,Qt::Key_Up);pump();ready(w);
        const auto target=controlTarget(ControlKey::make(0,DeviceKind::AyInstrument,7002),true);
        verify(w.song.find(target) && w.song.find(target)->first==PPQ && w.song.find(target)->keys.front().hold);
        auto gated=play(w,Rate);
        verify(std::equal(gated.begin(),gated.begin()+Rate,untreated.begin()));
        verify(std::any_of(untreated.begin()+Rate,untreated.end(),[](float v){return std::abs(v)>.001f;}));
        verify(std::none_of(gated.begin()+Rate,gated.end(),[](float v){return std::abs(v)>.001f;}));
        panel->close();pump();
        std::puts("AYPLUG Gate captured from Studio: first 24,000 frames unchanged, next 24,000 silent.");
    }
    auto song=std::make_unique<Song>(w.song);auto text=encode(*song);
    const auto path=root.filePath("test.ayaori");
    verify(w.saveAs(path));
    verify(!readFile(path).contains(installed.path.toUtf8()) && !readFile(path).contains("editor.json"));
    const auto dry=play(w,Rate);
    auto peak=std::max_element(dry.begin(),dry.end());
    verify(*peak>0.001f);
    QProcess child;
    child.setProcessChannelMode(QProcess::ForwardedChannels);
    child.start(QCoreApplication::applicationFilePath(),
        {"--smoke-ayplug","--reopen",root.path(),installed.id,installed.pin,fingerprint(dry)});
    verify(child.waitForStarted(3000) && child.waitForFinished(28000) &&
           child.exitStatus()==QProcess::NormalExit && !child.exitCode());
    w.load(*empty);w.openFile(path);ready(w);
    verify(*song==w.song && play(w,Rate)==dry);
    // Old profiles have no package version. Do not copy their authority
    // to the current binary blindly. Explicit relink preserves the preset.
    {
        const auto older=root.filePath("legacy.json");
        auto record=QJsonDocument::fromJson(readFile(settings+".abi2.json")).array().first().toObject();
        verify(record.take("version").toString()==installed.version);
        record.remove("declinedCompanion");
        const auto bytes=QJsonDocument(QJsonArray{record}).toJson(QJsonDocument::Compact);
        QFile legacy(older+".abi2.json");verify(legacy.open(QIODevice::NewOnly|QIODevice::WriteOnly));
        verify(legacy.write(bytes)==bytes.size());legacy.close();
        auto old=std::make_unique<Window>(true,older,root.path());old->show();pump();
        old->load(*song);pump();verify(old->ay->missing(0) && old->song==*song);
        Entry target;
        target.device=Device::Ayplug;target.role=Role::Instrument;
        target.location=installed.path;target.ayId=installed.id;target.ayPin=installed.pin;
        old->ay->attach(target,0,true);allow(*old,installed,false,true);ready(*old);
        verify(old->song==*song && play(*old,Rate)==dry);
        auto updated=QJsonDocument::fromJson(readFile(legacy.fileName())).array().first().toObject();
        verify(updated["version"]==installed.version && updated["editor"].toString().isEmpty());
    }
    w.activateWindow();pump();
    auto printer=w.ay->printer();
    for(const int rate:{44100,48000}){
        ExportSpec options;options.rate=rate;options.encoding=Encoding::Pcm16;options.end=2*PPQ;
        auto wav=pathOf(out.filePath("check-"+QString::number(rate)+".wav"));
        auto audio=printer.run(w.song,options,nullptr);
        exportSong(w.song,wav,options,nullptr,{},{},audio);
        const auto pcm=readWav(wav);verify(pcm->frames()==rate);
        if(rate==Rate){
            double error=0;
            for(size_t i=0;i<dry.size();++i)
                error=std::max(error,std::abs(std::clamp(double(dry[i]),-1.,1.)-pcm->pcm[i]/32768.));
            if(error>0.0001)std::fprintf(stderr,"WAV mismatch %.8f\n",error);
            verify(error<0.0001);
        }
    }
    printer={};w.load(*empty);pump();QThreadPool::globalInstance()->waitForDone(8000);
    const auto away=installed.path+".removed";
    verify(QDir().rename(installed.path,away));
    w.openFile(path);pump();verify(*song==w.song && w.ay->missing(0) && !w.ay->ready(0));
    verify(w.grab().save(out.filePath("missing.png")));
    auto muted=play(w,Rate);verify(std::all_of(muted.begin(),muted.end(),[](float f){return !f;}));
    verify(w.saveAs(root.filePath("unavailable.ayaori")));
    verify(readFile(root.filePath("unavailable.ayaori"))==readFile(path));
    verify(QDir().rename(away,installed.path));
    QFile bin(QDir(installed.path).filePath(installed.module));
    verify(bin.open(QIODevice::ReadWrite));auto first=bin.read(1);verify(first.size()==1);
    verify(bin.seek(0) && bin.putChar(first[0]^0x01));bin.close();
    w.load(*song);pump();verify(*song==w.song && w.ay->missing(0));
    verify(bin.open(QIODevice::ReadWrite) && bin.write(first)==1);bin.close();
    w.load(*song);ready(w);verify(play(w,Rate)==dry);
    w.ay->forget(0);verify(w.ay->missing(0) && *song==w.song);
    w.ay->relink(0);allow(w,installed,editor,false);ready(w);
    verify(w.song==*song && play(w,Rate)==dry);
    std::printf("AYPLUG workflow: %s, tempo %d, %.5f peak; checksum %s. New process, WAV, recovery, changed hash, revoke, relink OK.\n",
            qPrintable(installed.name),w.song.bpm,double(*peak),qPrintable(fingerprint(dry)));std::fflush(stdout);
    if(editor){
        auto* panel=QApplication::activeWindow();
        verify(panel && panel!=&w && panel->isWindow() && panel->isVisible() && panel->objectName()!="ayParameters");
        // The offscreen platform reports an 800px virtual monitor. Verify
        // both the small viewport and the resizable desktop editor.
        verify(panel->grab().save(out.filePath("editor-small.png")));
        panel->resize(960,600);pump();
        verify(panel->grab().save(out.filePath("editor.png")));
        w.ay->open(0);pump();verify(QApplication::activeWindow()==panel);
        // The companion owns its controls. An external integration test
        // may specify accessible object names without adding vendor code.
        const auto knobName=qEnvironmentVariable("AYAORI_QA_EDITOR_CONTROL");
        const auto keysName=qEnvironmentVariable("AYAORI_QA_EDITOR_PREVIEW");
        if(!knobName.isEmpty()){
            auto* control=panel->findChild<QAbstractSlider*>(knobName);
            verify(control && control->isVisible() && control->isEnabled());
            auto before=w.song.tracks[0].ay;
            key(*control,Qt::Key_Up);ready(w);
            auto after=w.song.tracks[0].ay;
            verify(before!=after && play(w,Rate)!=dry);
            w.undo(false);ready(w);verify(w.song.tracks[0].ay==before && play(w,Rate)==dry);
            w.undo(true);ready(w);verify(w.song.tracks[0].ay==after);
            w.undo(false);ready(w);verify(w.song.tracks[0].ay==before);
        }
        if(!keysName.isEmpty()){
            auto* keys=panel->findChild<QWidget*>(keysName);verify(keys && keys->isVisible());
            QKeyEvent down(QEvent::KeyPress,Qt::Key_Space,Qt::NoModifier);
            QKeyEvent up(QEvent::KeyRelease,Qt::Key_Space,Qt::NoModifier);
            QApplication::sendEvent(keys,&down);waitFor([&]{return w.sound.previewing();});
            std::array<float,4096> preview{};w.sound.pull(preview.data(),2048);
            verify(std::any_of(preview.begin(),preview.end(),[](float v){return std::abs(v)>0.00001f;}));
            QApplication::sendEvent(keys,&up);pump();verify(!w.sound.previewing());
        }
        w.sound.loop(false);w.sound.seek(0);w.sound.start();
        std::array<float,512> audio{};
        for(int i=0;i<113;++i){w.sound.pull(audio.data(),256);if(i%10==0)pump();}
        std::array<uint8_t,256> meters{};verify(w.ay->meters(0,meters.data(),meters.size())>0);
        QThread::msleep(55);pump();verify(panel->grab().save(out.filePath("editor-playing.png")));
        w.stop();verify(!w.ay->meters(0,meters.data(),meters.size()));
        const auto detailName=qEnvironmentVariable("AYAORI_QA_EDITOR_DETAIL");
        if(!detailName.isEmpty()){
            // A second pitch fixture, not part of the exported template.
            w.edit([&]{
                auto& n=w.clip().notes;
                n.front().pitch=74;n.front().slides.front().pitch=76;n.back().pitch=12;
            });
            ready(w);button(panel->findChild<QAbstractButton*>(detailName));
            w.sound.seek(0);w.sound.start();
            for(int i=0;i<194;++i){w.sound.pull(audio.data(),256);if(i%10==0)pump();}
            verify(w.ay->meters(0,meters.data(),meters.size())>0);
            QThread::msleep(55);pump();verify(panel->grab().save(out.filePath("editor-detail.png")));
            w.stop();
        }
        panel->close();pump();verify(!panel->isVisible());
        const auto header=QPoint(16,w.arrange->band(0).center().y());
        sendMouse(w.arrange,header,QEvent::MouseButtonDblClick);
        sendMouse(w.arrange,header,QEvent::MouseButtonRelease);
        pump();verify(panel->isVisible() && QApplication::activeWindow()==panel);
        QPointer<QWidget> first(panel);
        const auto identity=w.song.tracks[0].ay;
        pick(w,installed,out);verify(!QApplication::activeModalWidget());ready(w);
        QPointer<QWidget> second=QApplication::activeWindow();
        verify(first && first->isVisible() && second && second->isVisible() &&
               first!=second && second!=&w && w.ay->ready(1));
        QString dualProject;
        std::vector<float> dualMix;
        if(!knobName.isEmpty()){
            // Play a different pitch in the second copy. A test with
            // an empty second track cannot prove which instance moved.
            w.edit([&]{w.song.tracks[1].clips[0].notes.push_back({w.song.nextId++,0,4*PPQ,52,98});});
            ready(w);verify(w.ay->ready(1));
            auto* control=second->findChild<QAbstractSlider*>(knobName);verify(control && control->isVisible());
            auto* firstKnob=first->findChild<QAbstractSlider*>(knobName);verify(firstKnob && firstKnob->isVisible());
            auto original=w.song.tracks[1].ay;
            QDialog* tools=nullptr;
            for(auto* candidate:w.findChildren<QDialog*>("ayAutomation"))
                if(candidate->property("ayTrack").toInt()==1 && candidate->isVisible())tools=candidate;
            verify(tools && !tools->isWindow() && tools->window()==w.window());
            auto* arm=tools->findChild<QAbstractButton*>("captureArm");
            QAbstractButton* otherArm=nullptr;
            for(auto* candidate:w.findChildren<QDialog*>("ayAutomation"))
                if(candidate->property("ayTrack").toInt()==0)
                    otherArm=candidate->findChild<QAbstractButton*>("captureArm");
            verify(otherArm && otherArm!=arm && !otherArm->isChecked());
            auto* source=w.findChild<QLabel*>("ayCaptureSource");verify(source);
            w.changeView(View::Mixer);
            w.mixer->inspect(0);pump();
            verify(source->isVisible() && source->text().startsWith("1 · ") &&
                   otherArm->isVisible() && !arm->isVisible());
            button(w.toolbarAutomation);pump();verify(otherArm->isChecked());
            w.mixer->inspect(1);pump();
            verify(source->isVisible() && source->text().startsWith("2 · ") &&
                   !otherArm->isVisible() && !otherArm->isChecked() && arm->isVisible());
            w.mixer->inspect(devices::Master);pump();verify(!source->isVisible() && !arm->isVisible());
            w.changeView(View::Arrange);
            w.select(1,0);w.activateWindow();w.setFocus();pump();
            button(w.toolbarAutomation);pump();verify(arm->isChecked() && !otherArm->isChecked());
            verify(tools->grab().save(out.filePath("capture-companion.png")));
            const auto prior=std::make_unique<Song>(w.song);
            key(*firstKnob,Qt::Key_Up);ready(w);
            verify(w.song.tracks[0].ay!=identity && w.song.tracks[1].ay==original);
            verify(arm->isChecked() && w.song.automation==prior->automation);
            w.undo(false);ready(w);verify(w.song==*prior);
            const auto beforePlay=play(w,Rate);
            auto parameterName=knobName;
            const auto page=qEnvironmentVariable("AYAORI_QA_EDITOR_PAGE");
            if(!page.isEmpty()){
                // A page switch is not an edit. A reported toggle from the
                // newly visible page must instead produce a stepped lane.
                button(second->findChild<QAbstractButton*>(page));pump();
                verify(arm->isChecked() && w.song==*prior);
                auto* list=tools->findChild<QAbstractButton*>("captureList");
                verify(list && list->isVisible() && list->isEnabled());
                auto name=qEnvironmentVariable("AYAORI_QA_EDITOR_SWITCH");
                verify(name.startsWith("param"));
                button(second->findChild<QAbstractButton*>(name));pump();ready(w);
                verify(!arm->isChecked() && w.ay->ready(1) && w.song.tracks==prior->tracks);
                verify(w.song.automation.size()==prior->automation.size()+1);
                const auto& captured=w.song.automation.back();
                verify(captured.target.key.bus()==1 && captured.target.key.parameter==name.mid(5).toUInt());
                verify(captured.info.steps==1 && captured.keys[0].hold);
                const auto toggled=play(w,Rate);
                verify(std::equal(toggled.begin(),toggled.begin()+Rate,beforePlay.begin()));
                verify(!std::equal(toggled.begin()+Rate,toggled.end(),beforePlay.begin()+Rate));
                w.undo(false);ready(w);verify(w.song==*prior && play(w,Rate)==beforePlay);
                button(arm);pump();
                parameterName=qEnvironmentVariable("AYAORI_QA_EDITOR_MIX");
                verify(parameterName.startsWith("param"));
                control=second->findChild<QSlider*>(parameterName);
                verify(control && control->isVisible() && control->isEnabled());
                verify(second->grab().save(out.filePath("capture-mix.png")));
                std::puts("ABI 2.1: page switch ignored, toggle changed only the selected interval, Undo restored playback.");
            }
            const auto stems=w.ay->snapshot(w.song);
            verify(stems[0] && stems[1] && arm->isChecked());
            // Exercise the companion's actual pointer path: multiple SETs
            // in one drag must still produce a single undoable clip.
            const auto center=control->rect().center();
            drag(control,center,center-QPoint(0,12));pump();ready(w);
            verify(w.ay->ready(1) && !arm->isChecked() && w.song.tracks[0].ay==identity && w.song.tracks[1].ay==original);
            verify(w.song.automation.size()==prior->automation.size()+1);
            const auto& clip=w.song.automation.back();
            verify(clip.target.key.bus()==1 && clip.target.key.device==DeviceKind::AyInstrument);
            if(parameterName.startsWith("param"))verify(clip.target.key.parameter==parameterName.mid(5).toUInt());
            verify(clip.first==PPQ && clip.end==3*PPQ && clip.lane==1);
            verify(w.grab().save(out.filePath("capture-lane.png")));
            const auto after=w.ay->snapshot(w.song);
            verify(after[0]==stems[0] && after[1]!=stems[1]);
            dualMix=play(w,Rate);
            verify(std::equal(dualMix.begin(),dualMix.begin()+Rate,beforePlay.begin()));
            verify(!std::equal(dualMix.begin()+Rate,dualMix.end(),beforePlay.begin()+Rate));
            dualProject=root.filePath("dual.ayaori");
            verify(w.saveAs(dualProject));
            w.undo(false);ready(w);verify(w.song==*prior && play(w,Rate)==beforePlay);
            w.undo(false);ready(w);verify(w.song.tracks[1].clips[0].notes.empty());
        }
        w.undo(false);ready(w);
        verify(!w.song.tracks[1].active && !second && first && first->isVisible());
        first->close();
        if(!dualProject.isEmpty()){
            w.load(*empty);w.openFile(dualProject);ready(w);verify(w.ay->ready(1));
            verify(w.song.automation.back().target.key.bus()==1 && play(w,Rate)==dualMix);
            ExportSpec opts;opts.encoding=Encoding::Pcm16;opts.end=2*PPQ;
            const auto target=pathOf(out.filePath("capture-dual.wav"));
            auto stems=w.ay->printer().run(w.song,opts,nullptr);
            exportSong(w.song,target,opts,nullptr,{},{},stems);
            auto audio=readWav(target);verify(audio && audio->pcm.size()==dualMix.size());
            for(size_t n=0;n<dualMix.size();++n)verify(std::abs(audio->pcm[n]-quantize(dualMix[n]))<=1);
            std::puts("ABI 2.1: only companion #2 captured a lane, #1 unchanged, one undo, reopen and WAV match.");
        }
    }
    w.load(*empty);
    w.install(*[&]()->const Entry*{
        for(int i=0;i<w.library->rowCount();++i)if(w.library->entry(i)->device==Device::Ayplug)return w.library->entry(i);
        throw std::runtime_error("Installed instrument not listed");
    }(),0);
    verify(!QApplication::activeModalWidget());ready(w);
    verify(w.clip().notes.empty() && w.saveAs(out.filePath("Instrument-template.ayaori")));
    {
        // A release may reuse a processor and companion unchanged. A new
        // declared version still needs a decision, even within one session.
        const auto path=QDir(installed.path).filePath("manifest.json");
        const auto bytes=readFile(path);
        auto manifest=QJsonDocument::fromJson(bytes).object();
        const auto update=installed.version=="8.8.8"?QString("8.8.9"):QString("8.8.8");
        manifest["version"]=update;
        auto write=[&](const QByteArray& data){
            QFile file(path);verify(file.open(QIODevice::WriteOnly) && file.write(data)==data.size());
        };
        write(QJsonDocument(manifest).toJson(QJsonDocument::Compact));
        Entry target;target.device=Device::Ayplug;target.role=Role::Instrument;
        target.location=installed.path;target.ayId=installed.id;target.ayPin=installed.pin;
        w.ay->attach(target,1);
        auto* reauthorize=review(w);
        auto* detail=reauthorize->findChild<QPlainTextEdit*>("ayPins");
        verify(detail && detail->toPlainText().contains(update));
        reauthorize->reject();pump();verify(!w.song.tracks[1].ay.binding);write(bytes);
    }
    if(editor){
        // The processor and canonical package directory are unchanged.
        // An updated editor descriptor must still require fresh approval.
        // This is a private test copy; never overwrite a loaded binary.
        QDir folder(installed.path);
        const auto meta=folder.filePath("editor.json");
        auto descriptor=QJsonDocument::fromJson(readFile(meta)).object();
        const QString file="NewEditor."+QFileInfo(installed.editor).suffix();
        const QByteArray payload="permission test only";
        QFile marker(folder.filePath(file));
        verify(marker.open(QIODevice::NewOnly|QIODevice::WriteOnly) && marker.write(payload)==payload.size());marker.close();
        descriptor["module"]=file;
        const auto pin=QString::fromLatin1(QCryptographicHash::hash(payload,QCryptographicHash::Sha256).toHex());
        descriptor["sha256"]=pin;
        const auto data=QJsonDocument(descriptor).toJson(QJsonDocument::Compact);
        QFile metadata(meta);
        verify(metadata.open(QIODevice::WriteOnly) && metadata.write(data)==data.size());metadata.close();
        Entry target;
        target.device=Device::Ayplug;target.role=Role::Instrument;
        target.location=installed.path;target.ayId=installed.id;target.ayPin=installed.pin;
        w.ay->attach(target,1);
        auto* reauthorize=review(w);
        auto* detail=reauthorize->findChild<QPlainTextEdit*>("ayPins");
        verify(detail && detail->toPlainText().contains(pin));
        reauthorize->reject();pump();verify(!w.song.tracks[1].ay.binding);
    }
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}

// These are external instruments from a disposable folder. The built-in
// Kinu code is never used to inspect, load or synthesize the supplied patch.
int hostedNoRefSmoke(const QStringList& args)try{
    verify(args.size()==8 && !args[2].isEmpty() && args[4]=="org.ayaori.noref");
    const auto source=native::inspect(args[3],args[4],args[5]);
    verify(!source.editorPin.isEmpty() && source.editorPin==args[7] && source.asset.isEmpty());
    verify(QDir().mkpath(args[2]));QDir out(args[2]);
    QTemporaryDir draft(out.absoluteFilePath("private-XXXXXX"));verify(draft.isValid());
    QDir root(draft.path());auto local=source;
    local.path=root.filePath("Devices/NoRef.ayplug");stage(source,local.path,true);
    const auto meta=QDir(local.path).filePath("editor.json");
    const auto descriptor=readFile(meta);
    auto rewrite=[&](const QByteArray& data){
        QFile f(meta);verify(f.open(QIODevice::WriteOnly) && f.write(data)==data.size());f.close();
    };
    for(const auto& tag:{"asset","assetSha256","extra"}){
        auto bad=QJsonDocument::fromJson(descriptor).object();bad[tag]=QStringLiteral("");
        rewrite(QJsonDocument(bad).toJson());
        verify(native::inspect(local.path,local.id,local.pin).editor.isEmpty());
    }
    rewrite(descriptor);
    auto studio=std::make_unique<Window>(true,root.filePath("options.json"),root.path());
    auto& w=*studio;
    w.resize(1240,820);w.show();w.activateWindow();pump();
    auto prefs=w.prefs;prefs.folders.add(Source::Plugins,root.filePath("Devices"));w.applyPreferences(prefs);
    waitFor([&]{return !w.library->scanning();});
    auto window=[]()->QWidget*{
        for(auto* it:QApplication::topLevelWidgets())
            if(it->objectName()=="noRefStudio" && it->isVisible())return it;
        return nullptr;
    };
    pick(w,local,out);
    verify(!window() && !w.findChild<QDialog*>("ayTrust") && !w.song.tracks[0].ay.binding);
    allow(w,local,true,true);ready(w);
    waitFor([&]{return !!window();});
    auto* editor=window();editor->resize(1180,772);editor->activateWindow();pump();
    verify(editor->isWindow() && editor->grab().save(out.filePath("noref-start.png")));
    auto control=[&](const char* name){
        auto* b=editor->findChild<QAbstractButton*>(name);
        if(!b)throw std::runtime_error(std::string("Missing NoRef control: ")+name);
        return b;
    };
    auto* apply=control("bankApply");
    const auto& binding=w.song.tracks[0].ay.binding;
    verify(binding && binding->bankSha.empty() && !apply->isEnabled());
    auto f=root.filePath("Edited.nrb");verify(QFile::copy(args[6],f));
    const auto original=readFile(f);
    verify(original.startsWith("NRB1") && original.size()>48);
    auto* chooser=control("bankChoose");
    choose({},chooser);verify(binding->bankSha.empty());
    choose(f,chooser,native::bankFilter(binding->id));ready(w);
    verify(binding->bankSha==QCryptographicHash::hash(original,QCryptographicHash::Sha256).toHex().toStdString());
    auto before=std::make_unique<Song>(w.song);
    button(control("bankEdit"));
    waitFor([&]{return apply->isVisible() && apply->isEnabled() && apply->text().startsWith("Apply ");});
    verify(w.song==*before);
    button(control("playback"));pump();
    auto* level=editor->findChild<QDoubleSpinBox*>("host7101");verify(level && level->isVisible());
    level->setValue(.45);level->editingFinished();ready(w);
    verify(w.song!=*before && binding->bankSha==before->tracks[0].ay.binding->bankSha);
    auto playback=std::make_unique<Song>(w.song);
    button(control("next"));button(control("remove"));pump();
    verify(w.song==*playback && editor->grab().save(out.filePath("noref-cut.png")));
    button(apply);
    waitFor([&]{return w.song!=*playback && apply->isEnabled();});ready(w);
    const auto changed=std::make_unique<Song>(w.song);
    auto bank=w.ay->bank(0);verify(bank && bank->bytes->bytes().size()+12==size_t(original.size()));
    const auto code=w.ay->printer().modules[0];native::sdk::Instance check(*code->module,Rate);
    code->restore(check,*binding,bank->bytes);verify(std::abs(check.get(7101)-.45f)<.001f);
    w.undo();ready(w);verify(w.song==*playback);
    waitFor([&]{return !apply->isEnabled();});
    button(control("bankRefresh"));waitFor([&]{return apply->isEnabled();});
    w.undo(true);ready(w);verify(w.song==*changed);
    waitFor([&]{return !apply->isEnabled();});button(control("bankRefresh"));
    waitFor([&]{return apply->isEnabled();});
    editor->close();pump();verify(!window());w.ay->open(0);pump();
    verify(window()==editor && apply->isEnabled());editor->close();pump();
    const int pitch=original.at(12)?36:uint8_t(original.at(32));
    w.activateWindow();w.changeView(View::Piano);pump();
    w.roll->changeTool(Roll::Draw);w.roll->bases[0]=pitch-8;w.sync();pump();
    tap(w.roll,w.roll->noteRect({0,0,Step,pitch,96}).center());ready(w);
    verify(!w.clip().notes.empty() && w.clip().notes.front().pitch==pitch);
    const auto audio=play(w,Rate);
    verify(std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.0001f;}));
    const auto session=root.filePath("NoRef.ayaori");
    verify(w.saveAs(session) && QFile::remove(f));
    const auto pin=binding->bankSha;
    w.openFile(session);ready(w);verify(binding->bankSha==pin && play(w,Rate)==audio);
    w.ay->open(0);pump();editor=window();verify(editor);
    auto* label=editor->findChild<QLabel*>("trackBank");
    verify(label && label->text().contains(QString::fromStdString(pin.substr(0,8))));
    editor->close();pump();
    std::printf("Studio NoRef editor: native approval, draft, one cut, Apply, stale Undo guard, reopen, MIDI %d PCM %s\n",
                pitch,qPrintable(fingerprint(audio)));
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}

namespace {
#ifndef Q_OS_WIN
// Never assume the runner's default Windows drive is suitable for user data.
QString saveBankPreset(Window& w,const native::Package& local,QString name,bool withMedia){
    const auto& binding=*w.song.tracks[0].ay.binding;
    const auto data=local.path+".data/"+local.id;
    const auto file=data+"/Presets/"+name+".aypreset";
    bool ok=false;
    QObject guard;
    QTimer::singleShot(0,&guard,[&]{
        auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        auto* copy=dialog->findChild<QCheckBox*>("presetWithMedia");
        auto* input=dialog->findChild<QLineEdit*>("presetName");
        auto* buttons=dialog->findChild<QDialogButtonBox*>();
        const bool available=binding.id==native::KinuId || binding.id==native::NoRefId;
        if(!input || !buttons || bool(copy)!=available || (copy && copy->isChecked()) ||
           (!copy && withMedia)){dialog->reject();return;}
        if(withMedia)copy->click();
        input->setText(name);
        buttons->button(QDialogButtonBox::Save)->click();
        ok=dialog->result()==QDialog::Accepted;
        if(!ok)dialog->reject();
    });
    w.ay->savePreset(0);
    verify(ok && QFileInfo(file).isFile());
    const auto saved=readFile(file);
    verify(saved.startsWith("AYP3") && !saved.contains(local.path.toUtf8()));
    const auto kind=binding.id==native::IvoryId?"sf2":binding.id==native::KinuId?"kinu":"nrb";
    const auto patch=preset::decode({reinterpret_cast<const uint8_t*>(saved.constData()),size_t(saved.size())},
                                    binding.id,{kind,binding.bankSha});
    verify(patch.state==binding.state && !binding.bankSha.empty());
    const auto side=data+"/media/"+QString::fromStdString(binding.bankSha)+".bin";
    verify(QFileInfo::exists(side)==withMedia);
    if(withMedia)verify(QCryptographicHash::hash(readFile(side),QCryptographicHash::Sha256)
                        .toHex().toStdString()==binding.bankSha);
    return file;
}
#endif
QStringList stageFactory(const native::Package& source,const native::Package& local){
    const QDir origin(source.path+"/Presets");
    const auto names=origin.entryList({"*.aypreset"},QDir::Files|QDir::NoSymLinks,QDir::Name);
    verify(names.size()>=8 && names.contains("Crosswind.aypreset"));
    verify(QDir().mkpath(local.path+"/Presets") && QDir().mkpath(local.path+"/media"));
    for(const auto& item:names){
        const auto src=origin.filePath(item);
        verify(QFileInfo(src).size()<=qint64(preset::max_bytes));
        const auto raw=readFile(src);
        const auto need=preset::required_media({reinterpret_cast<const uint8_t*>(raw.constData()),size_t(raw.size())},
                                               source.id.toStdString());
        verify(need.kind=="kinu");
        const auto medium="/media/"+QString::fromStdString(need.sha256)+".bin";
        verify(QFile::copy(src,local.path+"/Presets/"+item));
        if(!QFileInfo::exists(local.path+medium))verify(QFile::copy(source.path+medium,local.path+medium));
    }
    return names;
}
void factorySmoke(Window& w,const native::Package& local,const QStringList& names,QDir out,QDir root){
    const auto& binding=w.song.tracks[0].ay.binding;
    const auto initial=std::make_unique<Song>(w.song);
    const auto code=w.ay->printer().modules[0];
    const auto dir=local.path+"/Presets/";
    auto* button=w.findChild<QPushButton*>("ayFactoryPreset");
    verify(button && button->isVisible());
    const bool full=names.contains("Pluck - Vapor Pearls.aypreset");
    const auto title=full?QStringLiteral("Vapor Pearls"):QStringLiteral("Crosswind");
    const auto selected=dir+(full?"Pluck - Vapor Pearls.aypreset":"Crosswind.aypreset");
    const auto raw=readFile(selected);
    const auto need=preset::required_media({reinterpret_cast<const uint8_t*>(raw.constData()),size_t(raw.size())},
                                           binding->id);
    const auto path="/media/"+QString::fromStdString(need.sha256)+".bin";
    const auto bank=local.path+path;
    const auto spare=root.filePath("authentic.bin");
    auto untouched=[&]{
        verify(w.song==*initial && w.ay->ready(0) && !w.ay->bank(0) && binding->bankSha.empty());
    };
    auto browse=[&](bool accept,bool audition){
        std::exception_ptr failure;bool visited=false;QObject guard;
        QTimer::singleShot(0,&guard,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            try{
                verify(dialog->objectName()=="kinuFactoryBrowser");visited=true;
                auto* search=dialog->findChild<QLineEdit*>("factorySearch");
                auto* category=dialog->findChild<QComboBox*>("factoryCategory");
                auto* list=dialog->findChild<QListWidget*>("factorySounds");
                auto* next=dialog->findChild<QPushButton*>("factoryNext");
                auto* prev=dialog->findChild<QPushButton*>("factoryPrevious");
                auto* hear=dialog->findChild<QPushButton*>("factoryAudition");
                auto* actions=dialog->findChild<QDialogButtonBox*>();
                verify(search && category && list && next && prev && hear && actions);
                verify(list->count()==names.size());
                category->setCurrentText(full?"Pluck":"Classic");
                verify(list->count()>1 && (!full || list->count()<names.size()));
                const auto row=list->currentRow();next->click();verify(list->currentRow()==row+1);
                prev->click();verify(list->currentRow()==row);
                search->setText("no match 000");verify(list->count()==0 && !hear->isEnabled()
                                                        && !actions->button(QDialogButtonBox::Ok)->isEnabled());
                search->setText(title.toUpper());verify(list->count()==1 && list->currentItem()->text()==title);
                if(audition){
                    const auto prior=w.song.tracks[0].ay.binding;
                    const bool undo=w.history.canUndo();const int pos=w.sound.position();
                    hear->click();waitFor([&]{return w.sound.previewing();});
                    std::vector<float> pcm(2*4096);
                    w.sound.pull(pcm.data(),4096);
                    verify(std::any_of(pcm.begin(),pcm.end(),[](float v){return std::isfinite(v) && std::abs(v)>.0001f;}));
                    verify(w.song==*initial && w.song.tracks[0].ay.binding==prior && w.history.canUndo()==undo
                           && !w.sound.playing() && w.sound.position()==pos);
                    verify(dialog->grab().save(out.filePath("factory-browser.png")));
                }
                (accept?actions->button(QDialogButtonBox::Ok):actions->button(QDialogButtonBox::Cancel))->click();
            }catch(...){failure=std::current_exception();dialog->reject();}
        });
        button->click();
        if(failure)std::rethrow_exception(failure);
        verify(visited && !w.sound.previewing());
    };
    browse(false,true);untouched();
    verify(QFile::rename(bank,spare));
    w.ay->loadPreset(0,selected,true);untouched();
    auto write=[](QString file,const auto& bytes){
        QFile f(file);verify(f.open(QIODevice::NewOnly|QIODevice::WriteOnly));
        verify(f.write(reinterpret_cast<const char*>(bytes.data()),qsizetype(bytes.size()))==qsizetype(bytes.size()));
    };
    auto damaged=readFile(spare);damaged.back()^=1;write(bank,damaged);
    w.ay->loadPreset(0,selected,true);untouched();
    verify(QFile::remove(bank));
#ifndef Q_OS_WIN
    verify(QFile::link(spare,bank) && QFileInfo(bank).isSymbolicLink());
    w.ay->loadPreset(0,selected,true);untouched();verify(QFile::remove(bank));
#endif
    // A user-selected file with a valid signature outside the package must
    // not redirect the host to an arbitrary sibling media folder.
    const auto moved=root.filePath("other/Presets/Test.aypreset");
    verify(QDir().mkpath(root.filePath("other/Presets")) && QDir().mkpath(root.filePath("other/media")));
    verify(QFile::copy(selected,moved) && QFile::copy(spare,root.filePath("other")+path));
    w.ay->loadPreset(0,moved);untouched();
    verify(QFile::rename(spare,bank));
    const auto reject=[&](auto bytes){
        auto bad=dir+"Broken.aypreset";write(bad,bytes);
        w.ay->loadPreset(0,bad,true);untouched();verify(QFile::remove(bad));
    };
    auto corrupt=raw;corrupt.back()^=1;reject(corrupt);
    corrupt=raw;corrupt[5]=2;reject(corrupt);
    reject(raw+"trailer");reject(QByteArray(qsizetype(preset::max_bytes)+1,'x'));
    reject(preset::encode(native::NoRefId,binding->state,need));
    reject(preset::encode(native::KinuId,binding->state,{"nrb",need.sha256}));
    reject(preset::encode(native::KinuId,native::sdk::State{1,2,3},need));
    browse(true,false);ready(w);
    auto statusName=[&]{auto* label=w.findChild<QLabel*>("ayBankStatus");
        verify(label && label->isVisible() && label->text()==title);};
    statusName();
    verify(binding->bankSha==need.sha256 && w.ay->bank(0));
    const auto first=std::make_unique<Song>(w.song);
    w.undo();ready(w);untouched();w.undo(true);ready(w);verify(w.song==*first);
#ifndef Q_OS_WIN
    // Save settings only. After Undo no media is bound; the exact file in
    // the factory media folder restores this patch without copying audio.
    const auto user=saveBankPreset(w,local,"Crosswind-settings",false);
    w.undo();ready(w);untouched();
    const auto data=local.path+".data/"+local.id;
    verify(!QFileInfo::exists(data+"/media"));
    w.ay->loadPreset(0,user);ready(w);verify(w.song==*first && !QFileInfo::exists(data+"/media"));
    w.undo();ready(w);untouched();
    verify(QDir().mkpath(data+"/media"));
    write(data+path,damaged);
    w.ay->loadPreset(0,user);untouched();verify(QFile::remove(data+path));
    verify(QFile::link(bank,data+path));w.ay->loadPreset(0,user);untouched();
    verify(QFile::remove(data+path));
    w.ay->loadPreset(0,user);ready(w);verify(w.song==*first);
#endif
    verify(button->window()->grab().save(out.filePath("factory.png")));
    for(const auto& name:names){
        const auto item=dir+name;
        const auto bytes=readFile(item);
        const std::span<const uint8_t> view{reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())};
        const auto media=preset::required_media(view,binding->id);
        w.ay->loadPreset(0,item,true);ready(w);
        verify(binding->bankSha==media.sha256 && w.ay->bank(0));
        native::sdk::Instance proof(*code->module,Rate);
        verify(proof.bind(w.ay->bank(0)->bytes) && proof.load(preset::decode(view,binding->id,media).state));
        verify(proof.save()==binding->state);
    }
    w.ay->loadPreset(0,selected,true);ready(w);verify(w.song==*first);
    // Cold restore uses only project media after the read-only library moves.
    const auto project=root.filePath("Factory.ayaori");
    auto* panel=button->window();panel->close();pump();
    w.activateWindow();w.changeView(View::Piano);pump();
    w.roll->changeTool(Roll::Draw);w.roll->bases[0]=48;w.sync();pump();
    tap(w.roll,w.roll->noteRect({0,0,Step,60,96}).center());ready(w);
    const auto audio=play(w,Rate);
    verify(std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.0001f;}));
    verify(w.saveAs(project) && !readFile(project).contains(root.path().toUtf8()));
    // Keep an official package's inventory intact on process/project reload.
    // The local eight-preset fixture also exercises a missing factory source.
    if(!updates::verifiedPinnedPlugin(local.path,local.id,local.version))verify(QFile::rename(bank,spare));
    w.openFile(project);ready(w);
    verify(binding->bankSha==need.sha256 && play(w,Rate)==audio);
    w.ay->open(0);pump();statusName();
    std::printf("Studio Kinu: %d explicit AYP3 factory presets, missing, corrupt, untrusted path, wrong id/schema/bank/DSP, Undo and standalone project PCM %s\n",
                int(names.size()),qPrintable(fingerprint(audio)));
}
} // namespace

int bankSmoke(const QStringList& args)try{
    if(args.size()==8)return hostedNoRefSmoke(args);
    verify(args.size()==7 && !args[2].isEmpty());
    auto source=native::inspect(args[3],args[4],args[5]);
    const bool kinu=source.id=="org.ayaori.kinu";
    verify(kinu || source.id=="org.ayaori.noref");
    verify(QDir().mkpath(args[2]));QDir out(args[2]);
    QTemporaryDir draft(out.absoluteFilePath("private-XXXXXX"));verify(draft.isValid());
    QDir root(draft.path());auto local=source;
    local.path=root.filePath("Devices/"+QFileInfo(source.path).fileName());
    stage(source,local.path,false);
    const auto factories=kinu && args[6]=="--factory"?stageFactory(source,local):QStringList{};
    auto studio=std::make_unique<Window>(true,root.filePath("options.json"),root.path());
    auto& w=*studio;
    w.resize(1240,820);w.show();w.activateWindow();pump();
    auto prefs=w.prefs;prefs.folders.add(Source::Plugins,root.filePath("Devices"));w.applyPreferences(prefs);
    waitFor([&]{return !w.library->scanning();});
    pick(w,local,out);
    verify(!w.findChild<QDialog*>("ayTrust"));
    if(!updates::verifiedPinnedPlugin(local.path,local.id,local.version)){
        verify(!w.song.tracks[0].ay.binding);allow(w,local,false,true);
    }
    ready(w);
    const auto& binding=w.song.tracks[0].ay.binding;
    verify(binding && binding->id==source.id.toStdString() && binding->bankSha.empty());
    if(!factories.isEmpty()){factorySmoke(w,local,factories,out,root);return 0;}
    auto locate=[&]{
        auto* panel=w.findChild<QDialog*>("ayParameters");
        verify(panel && panel->isVisible() && panel->isWindow() && panel->windowFlags().testFlag(Qt::WindowCloseButtonHint));
        return panel;
    };
    auto buttonFor=[&]{
        auto* opener=locate()->findChild<QPushButton*>("ayChooseBank");
        verify(opener && opener->isVisible());
        return opener;
    };
    auto adjust=[&]{
        auto* value=locate()->findChild<QDoubleSpinBox*>(kinu?"ayParam103":"ayParam7101");
        verify(value);return value;
    };
    auto* opener=buttonFor();
    const auto suffix=kinu?".kinu":".nrb";
    const QString file=root.filePath(QString("Test")+suffix);
    const QString broken=root.filePath(QString("Broken")+suffix);
    verify(QFile::copy(args[6],file));
    QFile junk(broken);verify(junk.open(QIODevice::WriteOnly) && junk.write("corrupt")==7);junk.close();
    const auto filter=native::bankFilter(binding->id);
    const auto base=std::make_unique<Song>(w.song);
    choose({},opener,filter);verify(w.song==*base && !w.ay->bank(0));
    choose(broken,opener,filter);verify(w.song==*base && !w.ay->bank(0));
    choose(file,opener,filter);ready(w);
    const auto media=w.ay->bank(0);verify(media && !binding->bankSha.empty());
    const auto pin=binding->bankSha;
    verify(pin==QCryptographicHash::hash(readFile(file),QCryptographicHash::Sha256).toHex().toStdString());
    const auto code=w.ay->printer().modules[0];
    native::sdk::Instance expected(*code->module,Rate);
    verify(expected.bind(media->bytes) && expected.save()==binding->state);
    verify(locate()->grab().save(out.filePath("external-bank.png")));
    auto loaded=std::make_unique<Song>(w.song);
    w.undo();ready(w);verify(w.song==*base && !w.ay->bank(0));
    w.undo(true);ready(w);verify(w.song==*loaded && w.ay->bank(0));
    auto* spin=adjust();verify(spin->isEnabled());
    spin->setValue(kinu?21.5:.85);spin->editingFinished();ready(w);
    verify(w.song!=*loaded && binding->bankSha==pin && expected.load(binding->state));
    const auto edit=std::make_unique<Song>(w.song);
#ifndef Q_OS_WIN
    const auto saved=saveBankPreset(w,local,"Patch",false);
    w.undo();ready(w);verify(w.song==*loaded);
    w.ay->loadPreset(0,saved);ready(w);verify(w.song==*edit);
    const auto complete=saveBankPreset(w,local,"With bank",true);
    w.undo();ready(w);w.undo();ready(w);verify(w.song==*base && !w.ay->bank(0));
    w.ay->loadPreset(0,complete);ready(w);verify(w.song==*edit && w.ay->bank(0));
    w.undo();ready(w);verify(w.song==*base);
    choose(file,opener,filter);ready(w);verify(w.song==*loaded);
    w.ay->loadPreset(0,saved);ready(w);verify(w.song==*edit);
#endif
    choose(file,opener,filter);ready(w);verify(w.song==*edit);
    w.undo();ready(w);verify(w.song==*loaded);w.undo(true);ready(w);verify(w.song==*edit);
    locate()->close();pump();
    w.activateWindow();w.changeView(View::Piano);pump();
    w.roll->changeTool(Roll::Draw);w.roll->bases[0]=48;w.sync();pump();
    tap(w.roll,w.roll->noteRect({0,0,Step,60,96}).center());ready(w);
    verify(w.clip().notes.size()==1 && w.clip().notes.front().pitch==60);
    const auto audio=play(w,Rate);
    verify(std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.0001f;}));
    const auto song=std::make_unique<Song>(w.song);
    const auto session=root.filePath("Song.ayaori");
    verify(w.saveAs(session));
    const auto raw=readFile(session);
    verify(raw.contains(QByteArray::fromStdString(pin)) && !raw.contains(root.path().toUtf8()) && !raw.contains("Test."));
    const auto side=session+".media/media/"+QString::fromStdString(pin)+".bin";
    verify(QFileInfo::exists(side) && readFile(side)==readFile(file));
    verify(QFile::remove(side));w.openFile(session);
    waitFor([&]{return !w.ay->waiting();});
    verify(w.song==*song && w.ay->missing(0) && !w.ay->ready(0));
    w.ay->open(0);pump();
    opener=buttonFor();verify(opener->text().contains("Relink") && !adjust()->isEnabled());
    choose(broken,opener,filter);verify(w.song==*song && w.ay->missing(0));
    choose(file,opener,filter);ready(w);
    verify(w.song==*song && play(w,Rate)==audio && adjust()->isEnabled());
    locate()->close();pump();verify(w.saveAs(session) && QFile::remove(file));
    w.openFile(session);ready(w);verify(w.song==*song && play(w,Rate)==audio);
    w.ay->forget(0);verify(w.ay->missing(0));
    w.ay->relink(0);allow(w,local,false,true);ready(w);verify(w.song==*song && play(w,Rate)==audio);
    for(int rate:{44100,48000}){
        ExportSpec spec{Encoding::Pcm16,Bus::Mix,rate};
        auto print=w.ay->printer().run(w.song,spec,nullptr);
        verify(print[0] && !print[0]->chunks.empty());
        auto plan=compile(w.song,rate);plan.ayAudio=print;
        const auto wav=root.filePath(QString("Render-%1.wav").arg(rate));writeWav(plan,pathOf(wav));
        auto parsed=readWav(pathOf(wav));
        verify(parsed->rate==rate && std::any_of(parsed->pcm.begin(),parsed->pcm.end(),[](int16_t v){return v!=0;}));
    }
    std::printf("Studio %s: %zu bank bytes, native patch, parameter, Undo, relink, recall, WAV 44.1/48; PCM %s\n",
                qPrintable(local.name),media->bytes->bytes().size(),qPrintable(fingerprint(audio)));
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}

int ivorySmoke(const QStringList& args)try{
    verify(args.size()==6 && !args[2].isEmpty());
    auto source=native::inspect(args[3],"org.ayaori.ivory-cart",args[4]);
    verify(!source.editorPin.isEmpty() && source.editorPin==args[5]);
    verify(QDir().mkpath(args[2]));QDir out(args[2]);
    QTemporaryDir draft(out.absoluteFilePath("private-XXXXXX"));verify(draft.isValid());
    QDir root(draft.path());
    auto local=source;local.path=root.filePath("Devices/IvoryCart.ayplug");
    stage(source,local.path,true);
    auto studio=std::make_unique<Window>(true,root.filePath("options.json"),root.path());
    auto& w=*studio;
    w.resize(1240,820);w.show();w.activateWindow();pump();
    auto prefs=w.prefs;prefs.folders.add(Source::Plugins,root.filePath("Devices"));w.applyPreferences(prefs);
    waitFor([&]{return !w.library->scanning();});
    auto* noTrust=w.findChild<QDialog*>("ayParameters");
    verify(!noTrust && w.song.trackCount()==0 && !QFileInfo::exists(w.settingsPath+".abi2.json"));
    pick(w,local,out);
    verify(!w.findChild<QDialog*>("ayTrust") && !w.song.tracks[0].ay.binding);
    allow(w,local,true,true);ready(w);
    auto& binding=w.song.tracks[0].ay.binding;
    verify(binding && binding->bankSha.empty());
    auto window=[&]() -> QWidget* {
        for(auto* it:QApplication::topLevelWidgets())
            if(it->objectName()=="ivoryEditor" && it->isVisible())return it;
        return nullptr;
    };
    waitFor([&]{return !!window();});
    auto* editor=window();editor->resize(960,600);editor->activateWindow();pump();
    verify(editor->isWindow() && editor->grab().save(out.filePath("empty.png")));
    auto* programs=editor->findChild<QListView*>("programs");
    auto* search=editor->findChild<QLineEdit*>("search");
    auto* opener=editor->findChild<QPushButton*>("open");
    verify(programs && search && opener);
    auto sf=devices::factoryBank();
    auto makeBank=[&](QString filename,const auto& bytes){
        auto path=root.filePath(filename);QFile f(path);
        verify(f.open(QIODevice::WriteOnly) &&
            f.write(reinterpret_cast<const char*>(bytes.data()),qsizetype(bytes.size()))==qsizetype(bytes.size()));
        f.close();return path;
    };
    const auto good=makeBank("Original.sf2",sf);
    auto changed=sf;const std::string_view name="Thread Studies";
    auto nameAt=std::search(changed.begin(),changed.end(),name.begin(),name.end());
    verify(nameAt!=changed.end());*nameAt='B';
    const auto other=makeBank("Different.sf2",changed);
    const auto broken=makeBank("Broken.sf2",QByteArray("this is not a bank"));
    tap(editor,{453,188});waitFor([&]{return opener->isVisible();});
    verify(programs->model()->rowCount()==0);
    const auto empty=std::make_unique<Song>(w.song);
    choose({},opener);verify(w.song==*empty && !w.ay->bank(0));
    choose(broken,opener);verify(w.song==*empty && !w.ay->bank(0));
    choose(good,opener);ready(w);
    verify(w.ay->bank(0) && !binding->bankSha.empty());
    waitFor([&]{return programs->model()->rowCount()==2;});
    auto bound=std::make_unique<Song>(w.song);
    verify(editor->grab().save(out.filePath("studio-cartridge.png")));
    const auto originalPin=binding->bankSha;
    search->setText("001:007");pump();
    verify(programs->model()->rowCount()==1);
    auto r=programs->visualRect(programs->model()->index(0,0));
    const auto playhead=w.sound.position();
    tap(programs->viewport(),{r.right()-20,r.center().y()});
    waitFor([&]{return w.sound.previewing();});
    std::vector<float> preview(19200);
    w.sound.pull(preview.data(),9600);
    verify(!std::all_of(preview.begin(),preview.end(),[](float v){return v==0;}));
    verify(w.song==*bound && w.sound.position()==playhead);
    tap(programs->viewport(),r.center());
    waitFor([&]{return !programs->isVisible();});
    ready(w);verify(w.song!=*bound && !w.sound.previewing());
    auto glass=std::make_unique<Song>(w.song);
#ifndef Q_OS_WIN
    const auto sky=saveBankPreset(w,local,"Glass",false);
    w.undo();ready(w);verify(w.song==*bound);
    w.ay->loadPreset(0,sky);ready(w);verify(w.song==*glass && window()==editor);
#endif
    w.undo();ready(w);verify(w.song==*bound);
    w.undo(true);ready(w);verify(w.song==*glass && window()==editor);
    verify(editor->grab().save(out.filePath("studio-ivory.png")));
    editor->close();pump();

    w.activateWindow();w.changeView(View::Piano);pump();
    w.roll->changeTool(Roll::Draw);w.roll->bases[0]=48;w.sync();pump();
    tap(w.roll,w.roll->noteRect({0,0,Step,60,96}).center());
    verify(w.clip().notes.size()==1 && w.clip().notes.front().pitch==60);ready(w);
    const auto audio=play(w,Rate);
    verify(std::any_of(audio.begin(),audio.end(),[](float v){return std::abs(v)>.005f;}));
    const auto session=root.filePath("Song.ayaori");
    verify(w.saveAs(session));
    const auto expected=std::make_unique<Song>(w.song);
    const auto stash=session+".media/media/"+QString::fromStdString(originalPin)+".bin";
    verify(QFileInfo::exists(stash));
    const auto raw=readFile(session);
    verify(raw.contains(QByteArray::fromStdString(originalPin)) && !raw.contains("Original.sf2") &&
           !raw.contains(root.path().toUtf8()));
    const auto copy=root.filePath("Copy.ayaori");
    verify(w.saveAs(copy));
    const auto copied=copy+".media/media/"+QString::fromStdString(originalPin)+".bin";
    verify(QFileInfo::exists(copied) && readFile(copied)==readFile(stash));
    verify(QFile::remove(copied));
    w.openFile(copy);
    waitFor([&]{return !w.ay->waiting();});
    verify(w.song==*expected && w.ay->missing(0) && !w.ay->ready(0));
    try{
        (void)w.ay->printer().run(w.song,{},nullptr);
        verify(false);
    }catch(const std::runtime_error& e){
        verify(QString::fromUtf8(e.what()).contains("bank",Qt::CaseInsensitive));
    }
    w.ay->open(0);waitFor([&]{return !!window();});
    editor=window();editor->resize(960,600);pump();
    opener=editor->findChild<QPushButton*>("open");
    waitFor([&]{return opener->text().contains("Relink");});
    tap(editor,{453,188});waitFor([&]{return opener->isVisible();});
    choose(other,opener);verify(w.song==*expected && w.ay->missing(0));
    choose(good,opener);ready(w);verify(w.song==*expected && play(w,Rate)==audio);
    editor->close();pump();
    verify(w.saveAs(copy) && QFile::exists(copied) && QFile::remove(good));
    w.openFile(copy);ready(w);verify(w.song==*expected && play(w,Rate)==audio);

    // Export with the normal Studio snapshot and mix path, not the editor's
    // audition. Both rate conversions must actually produce stored audio.
    for(int rate:{44100,48000}){
        ExportSpec spec{Encoding::Pcm16,Bus::Mix,rate};
        auto prints=w.ay->printer().run(w.song,spec,nullptr);
        verify(prints[0] && !prints[0]->chunks.empty());
        auto exportPlan=compile(w.song,rate);
        exportPlan.ayAudio=prints;
        const auto path=root.filePath(QString("Rendered-%1.wav").arg(rate));
        writeWav(exportPlan,pathOf(path));
        const auto wav=readWav(pathOf(path));
        verify(wav->rate==rate && std::any_of(wav->pcm.begin(),wav->pcm.end(),[](int16_t v){return v!=0;}));
    }
    std::puts("Actual Studio Ivory Cart: trust, import, preview, selection/Undo, Piano Roll, Save As, exact relink, reopen and WAV");
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
// Optional integration check with an explicitly pinned plug-in. No binaries
// are embedded in the project or trusted on the receiving profile.
int portableBankSmoke(const QStringList& args)try{
    verify(args.size()==7 && !args[2].isEmpty() && QDir().mkpath(args[2]));
    const auto source=native::inspect(args[3],args[4],args[5]);
    const bool ivory=source.id=="org.ayaori.ivory-cart";
    const bool kinu=source.id=="org.ayaori.kinu";
    verify(ivory || kinu || source.id=="org.ayaori.noref");
    QDir out(args[2]);
    QTemporaryDir tmp(out.absoluteFilePath("portable-XXXXXX"));verify(tmp.isValid());
    QDir root(tmp.path());auto local=source;
    local.path=root.filePath("Devices/"+QFileInfo(source.path).fileName());
    stage(source,local.path,false);
    auto start=[&](const QString& profile){
        auto window=std::make_unique<Window>(true,root.filePath(profile),root.path());
        window->resize(1360,820);window->show();window->activateWindow();pump();
        auto prefs=window->prefs;prefs.folders.add(Source::Plugins,root.filePath("Devices"));
        window->applyPreferences(prefs);waitFor([&]{return !window->library->scanning();});
        return window;
    };
    const auto original=root.filePath(ivory?"Source.sf2":kinu?"Source.kinu":"Source.nrb");
    if(ivory && args[6]=="--test-font"){
        auto sf=devices::factoryBank();
        const std::string_view title="Thread Studies";
        auto at=std::search(sf.begin(),sf.end(),title.begin(),title.end());
        verify(at!=sf.end());*at='V';
        QFile bank(original);verify(bank.open(QIODevice::WriteOnly|QIODevice::NewOnly));
        verify(bank.write(reinterpret_cast<const char*>(sf.data()),qint64(sf.size()))==qint64(sf.size()));
    }else verify(QFile::copy(args[6],original));
    const auto bytes=readFile(original);
    const auto sha=QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex();
    auto owner=start("author.json");auto& a=*owner;
    pick(a,local,out);allow(a,local,false,true);ready(a);
    auto* panel=a.findChild<QDialog*>("ayParameters");
    verify(panel && panel->isVisible());
    const auto emptyBinding=a.song.tracks[0].ay.binding;
    verify(emptyBinding && emptyBinding->bankSha.empty());
    choose(original,panel->findChild<QPushButton*>("ayChooseBank"),native::bankFilter(source.id.toStdString()));
    ready(a);
    verify(a.ay->bank(0) && a.ay->bank(0)->bytes->key()==sha.toStdString());
    if(!ivory){
        const auto old=a.song.tracks[0].ay.binding->state;
        auto* value=panel->findChild<QDoubleSpinBox*>(kinu?"ayParam103":"ayParam7101");
        verify(value && value->isEnabled());
        value->setValue(kinu?21.5:.85);value->editingFinished();ready(a);
        verify(a.song.tracks[0].ay.binding->state!=old);
    }
    panel->close();pump();a.activateWindow();a.changeView(View::Piano);pump();
    a.roll->changeTool(Roll::Draw);a.roll->bases[0]=48;a.sync();pump();
    tap(a.roll,a.roll->noteRect({0,0,Step,60,96}).center());ready(a);
    verify(a.clip().notes.size()==1 && a.clip().notes.front().pitch==60);
    auto pcm=[](Window& w,int rate){
        ExportSpec spec{Encoding::Pcm16,Bus::Mix,rate};
        auto prints=w.ay->printer().run(w.song,spec,nullptr);
        verify(prints[0] && !prints[0]->chunks.empty());
        auto plan=std::make_unique<Plan>(compile(w.song,rate));plan->ayAudio=prints;
        std::vector<float> result(2*rate);
        render(*plan,0,rate,result.data());
        verify(std::any_of(result.begin(),result.end(),[](float v){return std::abs(v)>.00001f;}));
        return result;
    };
    const auto low=pcm(a,44100),high=pcm(a,48000);
    // Check an externally linked SF2 before switching to a collected copy.
    if(ivory){
        verify(a.saveProjectFolder(root.path(),"Link",false,false));
        const auto link=a.file;
        verify(!readFile(link).contains(root.path().toUtf8()) && !QFileInfo::exists(link+".media"));
        verify(!QFileInfo::exists(root.filePath("Link/SoundFonts")));
        a.newProject();a.openFile(link);ready(a);
        verify(pcm(a,44100)==low && pcm(a,48000)==high);
    }
    // Kinu/NoRef custom presets and their banks travel even with Copy off.
    verify(a.saveProjectFolder(root.path(),"Mix",false,ivory));
    const auto song=std::make_unique<Song>(a.song);
    const auto state=song->tracks[0].ay.binding->state;
    const auto raw=readFile(a.file);
    verify(!raw.contains(root.path().toUtf8()) && !raw.contains("Source.") && raw.contains(sha));
    const auto moved=root.filePath("Recipient");
    // Releasing the last owner retires the gathered media and preset,
    // never the original or another project's independently owned copy.
    const auto filename=sha+(ivory?".sf2":".bin");
    const auto recovery=root.filePath("Mix/Recovery/"+filename);
    const auto inUse=ivory?root.filePath("Mix/SoundFonts/"+filename):a.file+".media/media/"+filename;
    const QDir presets(root.filePath("Mix/Presets"));
    const auto files=presets.entryList({"*.aypreset"},QDir::Files|QDir::NoSymLinks);
    verify(files.size()==(ivory?0:1));
    bool removed=false;
    a.edit([&]{removed=a.song.removeTrack(0);});pump();
    verify(removed && a.save() && !QFileInfo::exists(inUse));
    verify(readFile(recovery)==bytes && readFile(original)==bytes);
    if(!ivory)verify(!QFileInfo::exists(presets.filePath(files.front())) &&
                     QFileInfo::exists(root.filePath("Mix/Recovery/"+files.front())));
    verify(QFile::remove(original));
    a.undo();ready(a);
    verify(a.song==*song && a.save() && readFile(inUse)==bytes);
    verify(pcm(a,48000)==high);
    if(!ivory)verify(QFileInfo::exists(presets.filePath(files.front())));
    std::puts("Last-track removal, Recovery and Undo without original bank passed");
    owner.reset();pump();
    verify(!QFileInfo::exists(original) && QDir().rename(root.filePath("Mix"),moved));
    const auto project=moved+"/Mix.ayaori";
    const auto file=ivory?moved+"/SoundFonts/"+sha+".sf2":project+".media/media/"+sha+".bin";
    verify(readFile(file)==bytes);
    QString patch;
    if(!ivory){
        const QDir folder(moved+"/Presets");
        const auto names=folder.entryList({kinu?"Kinu-*.aypreset":"NoRef-*.aypreset"},QDir::Files|QDir::NoSymLinks);
        verify(names.size()==1);patch=folder.filePath(names.front());
        const auto data=readFile(patch);
        const auto restored=preset::decode({reinterpret_cast<const uint8_t*>(data.data()),size_t(data.size())},
                                          source.id.toStdString(),{kinu?"kinu":"nrb",sha.toStdString()});
        verify(restored.state==state);
    }
    auto guest=start("recipient.json");auto& b=*guest;
    b.openFile(project);pump();verify(b.song==*song && b.ay->missing(0));
    verify(!QFileInfo::exists(b.settingsPath+".abi2.json"));
    if(auto* missing=b.findChild<QDialog*>("missingAssets")){missing->close();pump();}
    b.ay->relink(0);allow(b,local,false,true);ready(b);
    verify(b.song==*song && !b.missingBank(0));
    verify(pcm(b,44100)==low && pcm(b,48000)==high);
    verify(b.save() && readFile(file)==bytes);
    b.newProject();b.openFile(project);ready(b);
    verify(b.song==*song && pcm(b,44100)==low && pcm(b,48000)==high);
    if(!ivory){
        // A state without a bound bank cannot silently satisfy this test
        // from the active voice or the plug-in package; stage() copied no media.
        b.edit([&]{b.song.tracks[0].ay.binding=emptyBinding;});ready(b);
        verify(!b.ay->bank(0) && b.song.tracks[0].ay.binding->bankSha.empty());
        auto cleared=std::make_unique<Song>(b.song);
        bool inProject=false;
        QObject chooser;
        QTimer::singleShot(0,&chooser,[&]{
            auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            inProject=dialog->directory().absolutePath()==QFileInfo(patch).absolutePath();
            dialog->selectFile(patch);static_cast<QDialog*>(dialog)->accept();
            if(dialog->isVisible())dialog->reject();
        });
        b.ay->loadPreset(0);ready(b);
        verify(inProject && b.song.tracks[0].ay.binding->state==state && pcm(b,48000)==high);
        // A sibling project has no implicit permission to open this bank.
        b.load(*cleared);ready(b);
        verify(b.saveProjectFolder(root.path(),"Other",false,false));
        b.ay->loadPreset(0,patch);ready(b);
        verify(!b.ay->bank(0) && b.song.tracks[0].ay.binding->bankSha.empty());
        verify(b.status->text().contains("matching") && !QFileInfo::exists(b.file+".media"));
        std::puts("Project-local preset chooser, restoration without active bank, isolated sibling passed");
    }
    std::printf("Portable %s: %lld bytes; fresh profile, explicit trust, no original, 44.1/48 kHz PCM %s / %s\n",
                qPrintable(local.name),static_cast<long long>(bytes.size()),qPrintable(fingerprint(low)),qPrintable(fingerprint(high)));
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
} // namespace ui
