// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include "bounce.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QTemporaryDir>
#include <set>

namespace ui {
namespace {
constexpr std::array switches{"enableWav","enableFlac","enableMp3","enableOpus"};
int info(QDialog& d,QString art){
    d.findChild<QLineEdit*>("infoTitle")->setText("夜の路線");
    d.findChild<QLineEdit*>("infoArtist")->setText("Аяори & Zoë");
    d.findChild<QLineEdit*>("infoGenre")->setText("Electronic");
    d.findChild<QLineEdit*>("infoDate")->setText("2026-09-10");
    d.findChild<QLineEdit*>("infoAlbum")->setText("Night.v2");
    d.findChild<QLineEdit*>("infoAlbumArtist")->setText("Écho");
    d.findChild<QSpinBox*>("infoTrack")->setValue(3);d.findChild<QSpinBox*>("infoTrackTotal")->setValue(8);
    d.findChild<QSpinBox*>("infoDisc")->setValue(1);d.findChild<QSpinBox*>("infoDiscTotal")->setValue(2);
    d.findChild<QPlainTextEdit*>("infoNotes")->setPlainText("STUDIO_ONLY_NEVER_EXPORT");
    QMimeData data;data.setUrls({QUrl::fromLocalFile(art)});
    QDragEnterEvent enter({8,8},Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&d,&enter);
    QDropEvent drop(QPointF(8,8),Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&d,&drop);CHECK(drop.isAccepted());
    d.findChild<QPushButton*>("saveInfo")->click();
    return 0;
}
int retry(QDialog& d,const QString& dir){
    // Changing the selected codec can expose an existing file even when
    // the typed name itself is unused. Exercise both answers, then edit
    // the existing file while confirmation is open. Retry without reopening.
    auto* dest=d.findChild<QLineEdit*>("destination");
    auto* error=d.findChild<QLabel*>("exportError");
    auto* list=d.findChild<QPlainTextEdit*>("outputFiles");
    auto* save=d.findChild<QPushButton*>("render");
    CHECK(dest && list && error && save);
    const auto path=QDir(dir).filePath("collision.v2.wav");
    auto replace=[&](QByteArray bytes){
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes)==bytes.size() && file.flush();
    };
    CHECK(replace("initial"));
    dest->setText(QDir(dir).filePath("collision.v2.mp3"));
    CHECK(list->toPlainText()=="Replace?  collision.v2.wav");
    for(bool yes:{false,true}){
        bool prompt=false;
        QTimer driver;
        QTimer::singleShot(0,&driver,[&]{
            auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if(!box)return;
            prompt=box->defaultButton()==box->button(QMessageBox::No) &&
                box->text().contains(QDir::toNativeSeparators(path)) &&
                (!yes || replace("edited while confirming"));
            box->button(yes?QMessageBox::Yes:QMessageBox::No)->click();
        });
        save->click();
        CHECK(prompt && d.isVisible());
        if(yes){
            QElapsedTimer timeout;timeout.start();
            while(!save->isEnabled() && timeout.elapsed()<5000)
                QApplication::processEvents(QEventLoop::AllEvents|QEventLoop::WaitForMoreEvents,20);
            CHECK(save->isEnabled() && dest->isEnabled() && error->isVisible());
            CHECK(error->text().contains(QDir::toNativeSeparators(path)));
        }
        QFile existing(path);CHECK(existing.open(QIODevice::ReadOnly));
        CHECK(existing.readAll()==(yes?"edited while confirming":"initial"));
    }
    dest->setText(QDir(dir).filePath("retry.v3"));
    CHECK(!error->isVisible() && list->toPlainText()=="retry.v3.wav");
    d.findChild<QComboBox*>("range")->setCurrentIndex(2);
    d.findChild<QSpinBox*>("lastBar")->setValue(1);
    save->click();return 0;
}
int inspect(QDialog& d,QString dir,int available){
    auto* rate=d.findChild<QComboBox*>("sampleRate");
    auto* type=d.findChild<QComboBox*>("exportType");
    auto* depth=d.findChild<QComboBox*>("format");
    auto* power=d.findChild<QCheckBox*>("enableWav");
    auto* fold=d.findChild<QToolButton*>("settingsWav");
    auto* scroll=d.findChild<QScrollArea*>();
    auto* tags=d.findChild<QCheckBox*>("includeTags");
    auto* go=d.findChild<QPushButton*>("render");
    CHECK(rate && depth && type && power && fold && scroll && tags && go && tags->isChecked());
    CHECK(power->isChecked() && depth->isVisible());
    tap(power,power->rect().center());CHECK(!go->isEnabled() && !depth->isVisible());
    key(*power,Qt::Key_Space);CHECK(go->isEnabled() && depth->isVisible());
    depth->setCurrentIndex(2);tap(fold,fold->rect().center());CHECK(!depth->isVisible() && power->isChecked());
    tap(fold,fold->rect().center());CHECK(depth->isVisible() && depth->currentIndex()==2);
    type->setCurrentIndex(1);CHECK(!rate->isVisible() && !power->isVisible() && !tags->isVisible());
    type->setCurrentIndex(0);CHECK(depth->isVisible() && depth->currentIndex()==2);
    for(int i=1;i<4;++i){
        auto* select=d.findChild<QCheckBox*>(switches[i]);CHECK(select && select->isEnabled()==bool(available&(1<<i)));
        if(select->isEnabled())tap(select,select->rect().center());
    }
    d.findChild<QComboBox*>("range")->setCurrentIndex(2);
    d.findChild<QSpinBox*>("lastBar")->setValue(1);
    d.findChild<QLineEdit*>("destination")->setText("Night.v2.WAV");
    d.resize(544,824);workflow::pump();CHECK(d.grab().save(dir+"/export.png"));
    for(auto size:{QSize(412,480),QSize(460,600),QSize(532,664),QSize(640,760),QSize(810,900)}){
        d.resize(size);workflow::pump();
        CHECK(d.width()==size.width() && scroll->horizontalScrollBar()->maximum()==0);
        if(size.width()==412){
            CHECK(d.grab().save(dir+"/export-compact.png"));
            type->setFocus();workflow::pump();
            std::set<QString> seen;
            for(int i=0;i<80;++i){
                auto* item=QApplication::focusWidget();CHECK(item);
                if(item->objectName()!="qt_spinbox_lineedit")seen.insert(item->objectName());
                key(*item,Qt::Key_Tab);
            }
            auto checkTab=[&](const char* name){
                if(seen.count(name))return true;
                std::fprintf(stderr,"Missing keyboard target: %s\n",name);return false;
            };
            for(auto name:{"source","range","sampleRate","channels","firstBar","lastBar","format",
                    "enableWav","settingsWav","destination","includeTags","render","cancelExport",
                    "outputFiles","browseExport","outputFolder","exportType"})CHECK(checkTab(name));
            if(available&2)for(auto name:{"enableFlac","settingsFlac","flacDepth","flacLevel"})CHECK(checkTab(name));
            if(available&4)for(auto name:{"enableMp3","settingsMp3","mp3Rate","mp3Mode"})CHECK(checkTab(name));
            if(available&8)for(auto name:{"enableOpus","settingsOpus","opusRate"})CHECK(checkTab(name));
            std::printf("Keyboard at 412 px: %d named controls\n",int(seen.size()-seen.count("")));
        }
    }
    d.reject();return 0;
}
}
int exportSmoke(const QString& dir,bool full){
    using workflow::pump;
    CHECK(QDir().mkpath(dir));
    QTemporaryDir tmp(QDir(dir).absoluteFilePath("renders-XXXXXX"));CHECK(tmp.isValid());
    if(full)tmp.setAutoRemove(false);
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),tmp.path());
    auto& w=*owner;w.load(demo());w.resize(1440,900);w.show();w.activateWindow();w.setFocus();pump();
    auto* action=w.findChild<QAction*>("fileExport");CHECK(action && w.fileMenu->actions().contains(action));
    auto dialog=[&](bool f11,auto step){
        int result=-1;QTimer watch;
        watch.setInterval(30000);
        QObject::connect(&watch,&QTimer::timeout,&w,[&]{
            if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){
                if(auto* error=d->findChild<QLabel*>("exportError"))std::fprintf(stderr,"%s\n",qPrintable(error->text()));
                d->reject();
            }
            result=1;
        });
        watch.start();w.activateWindow();w.setFocus();pump();
        QTimer::singleShot(0,&watch,[&]{
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d)return;
            result=step(*d);if(result)d->reject();
        });
        if(f11)key(w,Qt::Key_F11);else action->trigger();
        watch.stop();pump();return result;
    };
    auto art=tmp.filePath("art.png");
    QImage cover(256,256,QImage::Format_RGB32);cover.fill(blue);
    {QPainter p(&cover);p.drawImage(cover.rect(),QImage(":/studio/ayaori.png"));}
    CHECK(cover.save(art));
    CHECK(dialog(true,[&](QDialog& d){return info(d,art);})==0);
    const auto project=tmp.filePath("Night.v2.ayaori");
    CHECK(w.song.info.cover && w.saveAs(project));
    w.newProject();w.openFile(project);pump();CHECK(w.song.info.cover && w.song.info.showCard());
    auto* card=w.findChild<QDialog*>("projectCard");CHECK(card && !card->isModal());card->close();pump();
    int available=1;
    for(int i=1;i<4;++i)if(bounce::codecProblem(bounce::Format(i),bounce::codecRoot()).isEmpty())available|=1<<i;
    CHECK(dialog(false,[&](QDialog& d){return inspect(d,dir,available);})==0);
    const auto unchanged=w.song;
    QTemporaryDir retryDir;CHECK(retryDir.isValid());
    CHECK(dialog(false,[&](QDialog& d){return retry(d,retryDir.path());})==0);
    CHECK(w.song==unchanged && QFileInfo(retryDir.filePath("retry.v3.wav")).size()>44);
    CHECK(!QFileInfo::exists(retryDir.filePath("collision.v2.mp3")));
    std::puts("Changed destination, decline, stale confirmation and one-dialog retry passed");
    int outputs=0;
    for(int pass=0;pass<(full?5:1);++pass)for(int mode=0;mode<(full?3:1);++mode){
        const auto dest=tmp.filePath(QString("set%1-%2").arg(pass).arg(mode)+(mode==2?"":"-mix.v2.wav"));
        CHECK(dialog(false,[&](QDialog& d){
            auto select=[&](QString id,int value){d.findChild<QComboBox*>(id)->setCurrentIndex(value);};
            select("source",mode==2?1:mode==1?2:0);select("range",2);
            d.findChild<QSpinBox*>("lastBar")->setValue(1);
            select("sampleRate",mode==0?1:mode==1?2:0);select("channels",mode==1?1:0);
            select("format",pass%2);
            for(int i=1;i<4;++i)if(available&(1<<i))d.findChild<QCheckBox*>(switches[i])->click();
            select("flacDepth",pass%2);select("flacLevel",pass*2);select("mp3Rate",pass);
            select("mp3Mode",pass%2);select("opusRate",pass+2);
            auto* tags=d.findChild<QCheckBox*>("includeTags");CHECK(tags->isChecked());
            if(pass==4)tags->click();
            d.findChild<QLineEdit*>("destination")->setText(dest);
            d.findChild<QPushButton*>("render")->click();return 0;
        })==0);
        CHECK(w.status->text().startsWith("Exported ") && w.song==unchanged);
        for(int i=0;i<4;++i)if(available&(1<<i)){
            if(mode==2){
                for(int t=0;t<MaxTracks;++t)if(w.song.tracks[t].active){
                    CHECK(QFileInfo(QDir(dest).filePath(QString::fromStdString(stemLabel(w.song,t))+bounce::extensions[i])).size()>0);
                    ++outputs;
                }
            }else{
                CHECK(QFileInfo(bounce::outputPath(dest,bounce::extensions[i])).size()>0);++outputs;
            }
        }
    }
    // Removing artwork must affect newly rendered files, not just the
    // thumbnail. Keep one public field, then remove that last field too.
    QTemporaryDir resetDir(QDir(dir).absoluteFilePath("reset-XXXXXX"));CHECK(resetDir.isValid());
    if(full)resetDir.setAutoRemove(false);
    for(bool blank:{false,true}){
        CHECK(dialog(true,[&](QDialog& d){
            auto* remove=d.findChild<QPushButton*>("removeCover");CHECK(remove->isEnabled()!=blank);
            if(!blank)remove->click();
            for(auto name:{"infoTitle","infoAlbum","infoAlbumArtist","infoDate","infoGenre"})
                d.findChild<QLineEdit*>(name)->clear();
            if(blank)d.findChild<QLineEdit*>("infoArtist")->clear();
            for(auto name:{"infoTrack","infoTrackTotal","infoDisc","infoDiscTotal"})
                d.findChild<QSpinBox*>(name)->setValue(0);
            d.findChild<QPushButton*>("saveInfo")->click();return 0;
        })==0);
        const auto bare=resetDir.filePath(blank?"Notes.only":"Artist.only");
        CHECK(!w.song.info.cover && w.song.info.hasTags()!=blank && w.saveAs(bare+".ayaori"));
        w.newProject();w.openFile(bare+".ayaori");pump();
        CHECK(!w.song.info.cover && !w.song.info.notes.empty());
        auto* summary=w.findChild<QDialog*>("projectCard");CHECK(summary);summary->close();pump();
        CHECK(dialog(false,[&](QDialog& d){
            auto* tags=d.findChild<QCheckBox*>("includeTags");
            CHECK(tags->isEnabled()!=blank && tags->isChecked()!=blank);
            d.findChild<QComboBox*>("range")->setCurrentIndex(2);
            d.findChild<QSpinBox*>("lastBar")->setValue(1);
            for(int i=1;i<4;++i)if(available&(1<<i))d.findChild<QCheckBox*>(switches[i])->click();
            d.findChild<QLineEdit*>("destination")->setText(bare);
            d.findChild<QPushButton*>("render")->click();return 0;
        })==0);
        for(int i=0;i<4;++i)if(available&(1<<i)){
            QFile file(bare+bounce::extensions[i]);CHECK(file.open(QIODevice::ReadOnly));
            auto data=file.readAll();
            CHECK(!data.contains("STUDIO_ONLY_NEVER_EXPORT"));
            CHECK(!data.contains("METADATA_BLOCK_PICTURE") && !data.contains("image/png"));
            if(i==bounce::Wave || i==bounce::Mp3){
                CHECK(data.contains("TPE1")!=blank);
                CHECK(!data.contains("TIT2") && !data.contains("APIC"));
            }else{
                CHECK(data.contains("ARTIST=")!=blank);CHECK(!data.contains("TITLE="));
            }
        }
    }
    std::puts("New jobs after cover reset, artist only and notes only passed");
    std::printf("Real F11 + File Export: %d outputs, available mask %d, directory %s\n",outputs,available,qPrintable(tmp.path()));
    return 0;
}
}
