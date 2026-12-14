// SPDX-License-Identifier: GPL-3.0-only
#include "drive_save.hpp"
#include <QTemporaryDir>
#include <array>
#include <iostream>

using namespace ayaori::portable;
int main(int argc, char** argv) try {
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    auto check = [](bool ok,const char* why) { if (!ok) throw std::runtime_error(why); };
    const auto root=QCoreApplication::applicationDirPath();
    auto scratch=filePath(root);
    auto run = [&](Location& loc, auto drive) {
        QObject guard; bool okay=false;
        QTimer::singleShot(0,&guard,[&] {
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            okay=drive(dialog);
            if(dialog->isVisible()) dialog->reject();
        });
        static constexpr std::array<unsigned char,3> payload{'o','n','e'};
        auto path=saveDialog(nullptr,loc,"Save Kinu sound","kinu",payload);
        check(okay,"Unexpected modal route or refusal");
        return path;
    };
    auto unavailable=Location::builtin(
#ifdef _WIN32
            L"C:\\Program Files\\Ayaori",
#else
            "/mnt/c/Program Files/Ayaori",
#endif
            "org.ayaori.kinu");
    auto denied=run(unavailable,[](QDialog* dialog){
        return !dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->isEnabled() &&
                dialog->findChild<QLabel*>("saveStatus")->text().contains("outside C:") &&
                dialog->findChild<QPushButton*>("chooseDataFolder")->isEnabled();
    });
    check(denied.isEmpty(),"C: was not refused");
    std::cout<<"C: refusal leaves explicit folder choice available\n";
#ifdef _WIN32
    if(!detail::windowsDrive(detail::utf8(scratch)))return 0;
#endif
    QTemporaryDir tmp(root+"/portable-XXXXXX");
    check(tmp.isValid(),"Scratch");
    auto where=Location::builtin(filePath(tmp.path()),"org.ayaori.kinu");
    auto directory=display(where.directory());
    auto cancel=run(where,[](QDialog*){return true;});
    check(cancel.isEmpty()&&!QFileInfo::exists(directory),"Cancelled save wrote data");
    auto first=run(where,[&](QDialog* d){return test::save(d,directory,"First.kinu");});
    check(first==display(where.directory()/"First.kinu"),"First save did not use persistent root");
    QFile old(first);check(old.open(QIODevice::ReadOnly)&&old.readAll()=="one","First payload");
    old.close();
    for(auto invalid:{"First","../../Thing","LPT3","D:\\escape","Name:stream","Blank. "}) {
        auto failed=run(where,[&](QDialog* dialog) {
            dialog->findChild<QLineEdit*>("presetName")->setText(invalid);
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save)->click();
            auto why=dialog->findChild<QLabel*>("saveStatus")->text();
            return dialog->isVisible() && (why.contains("in use") || why.contains("simple file name"));
        });
        check(failed.isEmpty(),"Refused name had a result");
    }
    check(old.open(QIODevice::ReadOnly)&&old.readAll()=="one","Original changed after refusal");
    old.close();
    auto result=run(unavailable,[&](QDialog* dialog){
        return test::save(dialog,display(unavailable.directory()),"Picked",tmp.path());
    });
    check(result==display(where.directory()/"Picked.kinu")&&unavailable.directory()==where.directory(),
          "Explicit session-only folder change");
    check(QDir(directory).entryList(QDir::Files|QDir::Hidden).size()==2,"Stray files");
    std::cout<<"Default, Cancel, collision, traversal, reserved name and explicit non-C: recovery OK\n";
    return 0;
} catch(const std::exception& e){ std::cerr<<e.what()<<'\n';return 1; }
