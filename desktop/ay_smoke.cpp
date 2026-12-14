// SPDX-License-Identifier: GPL-3.0-only
// Test driver: --smoke-ayplug DIR /absolute/Example.ayplug id DSP-SHA [EDITOR-SHA]
// Never select the first library on a machine. Each test uses only an exact
// build and a disposable copy in a dedicated per-run directory.
#include "ay_host.hpp"
#include "window.hpp"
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
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QListView>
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
void allow(const native::Package& pkg,bool grantEditor,bool remember){
    auto d=modal("ayTrust");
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
    if(allowEditor){copy("editor.json");copy(from.editor);copy(from.asset);}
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
    verify(fingerprint(play(w,Rate))==expected);return 0;
}
} // namespace
int aySmoke(const QStringList& args)try{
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
    auto* trust=modal("ayTrust");
    verify(trust->grab().save(out.filePath("trust.png")));
    button(trust->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel));pump();
    verify(w.song==*empty && !w.history.canUndo() && !QFileInfo::exists(settings+".abi2.json"));
    pick(w,installed,out);allow(installed,false,true);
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
    verify(saved && QFileInfo(patch).isFile());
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
    tap(&r,cell(0,40));verify(w.clip().notes.size()==1 && w.clip().notes[0].pitch==40);
    ready(w);
    waitFor([&]{return w.sound.previewing();});w.sound.stopPreview();
    w.edit([&]{w.song.scaleRoot=0;w.song.scaleMode=1;w.song.scaleSnap=true;});
    r.bases[0]=12;w.sync();pump();
    tap(&r,cell(0,13));verify(w.clip().notes.size()==2 && w.clip().notes.back().pitch==13);
    verify(r.scale().nudge(13,12)==13 && r.scale().nearest(13)==13);
    for(int i=1;i<6;++i)tap(&r,cell(i*PPQ,12+((i+1)%6)));
    verify(w.clip().notes.size()==7);
    for(int i=0;i<6;++i)verify(w.clip().notes[i+1].pitch==12+((i+1)%6));
    verify(r.pitchName(12)=="C0" && r.pitchName(17)=="F0" && r.pitchName(40)=="E2");
    ready(w);verify(w.grab().save(out.filePath("commands.png")));
    // Keep the playable template empty: this is a separate two-note test.
    w.edit([&]{
        w.clip().notes.resize(2);w.clip().notes.front().length=4*PPQ;
        w.clip().notes.back().length=Step;
        w.song.cycle={PPQ,3*PPQ};w.song.scaleSnap=false;w.song.scaleMode=0;
    });
    r.bases[0]=35;r.selected=w.clip().notes.front().id;r.changeTool(Roll::Glide);w.sync();pump();
    verify(r.canGlide());
    drag(&r,cell(PPQ,42),cell(2*PPQ-Step,42),Qt::AltModifier);
    verify(w.clip().notes.front().slides.size()==1 && w.clip().notes.front().slides[0].pitch==42);
    r.changeTool(Roll::Draw);ready(w);
    verify(w.grab().save(out.filePath("slide.png")));
    w.changeView(View::Arrange);pump();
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
    w.ay->relink(0);allow(installed,editor,false);ready(w);
    verify(w.song==*song && play(w,Rate)==dry);
    std::printf("AYPLUG workflow: %s, tempo %d, MIDI 13+40 -> slide 42, %.5f peak; checksum %s. New process, WAV, recovery, changed hash, revoke, relink OK.\n",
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
            auto* control=panel->findChild<QSlider*>(knobName);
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
        pick(w,installed,out);allow(installed,true,false);ready(w);
        QPointer<QWidget> second=QApplication::activeWindow();
        verify(first && first->isVisible() && second && second->isVisible() &&
               first!=second && second!=&w && w.ay->ready(1));
        if(!knobName.isEmpty()){
            auto* control=second->findChild<QSlider*>(knobName);verify(control);
            auto original=w.song.tracks[1].ay;
            key(*control,Qt::Key_Up);ready(w);
            verify(w.song.tracks[0].ay==identity && w.song.tracks[1].ay!=original);
            w.undo(false);ready(w);verify(w.song.tracks[1].ay==original);
        }
        w.undo(false);ready(w);
        verify(!w.song.tracks[1].active && !second && first && first->isVisible());
        first->close();
    }
    w.load(*empty);
    w.install(*[&]()->const Entry*{
        for(int i=0;i<w.library->rowCount();++i)if(w.library->entry(i)->device==Device::Ayplug)return w.library->entry(i);
        throw std::runtime_error("Installed instrument not listed");
    }(),0);
    allow(installed,false,false);ready(w);
    verify(w.clip().notes.empty() && w.saveAs(out.filePath("Instrument-template.ayaori")));
    return 0;
}catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}
} // namespace ui
