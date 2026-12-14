// SPDX-License-Identifier: GPL-3.0-only
#include "studio.hpp"
#include "../../portable/drive_save.hpp"
#include "audio.hpp"
#include <QProcess>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QTest>
using namespace qa;
using namespace ay::ui;
namespace {
// Drive the same modal file dialogs as the desktop entry, including
// the two-stage Render MIDI action. No audio device is required.
void menu(Studio& window,QString text,QStringList files) {
    auto* file=window.menuBar()->actions().front()->menu();
    QAction* route=nullptr;
    for(auto* a:file->actions())if(a->text().startsWith(text))route=a;
    check(route!=nullptr,"menu command missing");
    bool okay=true;
    int attempts=0;
    QTimer driver;
    QObject::connect(&driver,&QTimer::timeout,&window,[&]{
        auto* modal=QApplication::activeModalWidget();
        if(modal && modal->objectName()=="portableSave" && !files.empty()){
            const auto dest=files.takeFirst();
            auto* box=qobject_cast<QDialog*>(modal);
            okay=ayaori::portable::test::save(box,QFileInfo(dest).absolutePath(),QFileInfo(dest).fileName());
            if(!okay&&box)box->reject();
            return;
        }
        auto* d=qobject_cast<QFileDialog*>(modal);
        if(!d || files.empty() || ++attempts>8) {
            if(auto* error=qobject_cast<QMessageBox*>(modal))std::cerr<<error->text().toStdString()<<'\n';
            okay=false;
            if(auto* box=qobject_cast<QDialog*>(modal))box->reject();
            return;
        }
        auto path=files.takeFirst();
        auto* entry=d->findChild<QLineEdit*>("fileNameEdit");
        if(!entry) {okay=false;d->reject();return;}
        entry->setFocus();
        entry->setText(path);
        static_cast<QDialog*>(d)->accept();
    });
    driver.start(20);
    route->trigger();
    driver.stop();
    if(!okay || !files.empty())throw std::runtime_error((text+" dialog route failed").toStdString());
}
QByteArray bytes(const QString& path) {
    QFile f(path);check(f.open(QIODevice::ReadOnly),"expected output file");return f.readAll();
}
}
int main(int argc,char** argv) try {
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    app.setApplicationName("AyaoriStudioTest");
    auto args=app.arguments();
    check(args.size()==4,"pass package, ay-demo and ay-midi");
    auto path=fs::canonical(filePath(args[1]));
    auto pin=readPin(path);
    QTemporaryDir tmp(QCoreApplication::applicationDirPath()+"/instrument-XXXXXX");
    check(tmp.isValid(),"test scratch");
    auto copy=filePath(tmp.path())/path.filename();
    fs::create_directory(copy);
    fs::copy_file(path/"manifest.json",copy/"manifest.json");
    auto binary=path.stem().string()+ay::suffix;
    fs::copy_file(path/binary,copy/binary);
    fs::create_directory(copy/"Resources");
    fs::copy_file(path/"Resources"/"chassis.jpg",copy/"Resources"/"chassis.jpg");
    Module m(fs::canonical(copy),pin);
    const auto key=QString::fromStdString(pin);
    auto base=tmp.filePath("Split Cartridge"),mid=base+".mid",preset=base+".aypreset";
    auto gui=tmp.filePath("Rendered.wav"),cli=tmp.filePath("Command.wav");
    const auto save=tmp.filePath(QFileInfo(args[1]).fileName()+".data/"+m.api->id+"/Presets/Edited.aypreset");
    check(QProcess::execute(args[2],{args[1],key,base})==0,"ay-demo failed");
    check(QProcess::execute(args[3],{args[1],key,mid,preset,cli})==0,"ay-midi failed");
    Studio window(m);window.show();QCoreApplication::processEvents();
    auto* editor=static_cast<AyPanel*>(window.centralWidget());
    auto old=editor->state();
    menu(window,"Open preset",{preset});
    check(old!=editor->state(),"preset not loaded");
    check(!QFileInfo(save).dir().exists(),"passive open wrote the preset directory");
    menu(window,"Save preset",{save});
    check(window.statusBar()->currentMessage().endsWith(QDir::toNativeSeparators(save)),"saved path not shown");
    check(readBounded(copy/"manifest.json",1024)==readBounded(path/"manifest.json",1024) &&
          ay::digest(readBounded(copy/binary,32*1024*1024))==pin,"package modified");
    menu(window,"Open preset",{save});
    check(window.statusBar()->currentMessage().endsWith(QDir::toNativeSeparators(save)),"loaded path not shown");
    check(bytes(preset)==bytes(save),"saved preset differed");
    menu(window,"Render MIDI",{mid,gui});
    check(bytes(gui).size()==2553644 && bytes(gui)==bytes(cli),"GUI and command-line differ");
    std::cout<<m.api->name<<": File -> Open, Save, Render MIDI equals CLI: 638400 stereo frames\n";
    return 0;
} catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
