// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "smoke_input.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QImageReader>
#include <QImageWriter>
#include <QLineEdit>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QTemporaryDir>

namespace ui {
namespace {
bool dropArt(QDialog& sheet,const QString& path){
    QMimeData data;data.setUrls({QUrl::fromLocalFile(path)});
    QDragEnterEvent enter({8,8},Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&sheet,&enter);
    QDropEvent drop(QPointF(8,8),Qt::CopyAction,&data,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&sheet,&drop);
    return enter.isAccepted() && drop.isAccepted();
}
}
int projectInfoSmoke(const QString& dir){
    using workflow::pump;
    CHECK(QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),tmp.path());
    auto& w=*owner;w.load(demo());w.resize(1440,900);w.show();w.activateWindow();w.setFocus();pump();
    auto* action=w.findChild<QAction*>("projectInfo");
    CHECK(action && w.projectMenu->actions().contains(action) && action->shortcut()==QKeySequence(Qt::Key_F11));
    const auto path=tmp.filePath("夜.ayaori"),cover=tmp.filePath("cover.png"),bad=tmp.filePath("bad.jpg");
    QImage image(256,256,QImage::Format_RGB32);
    {QPainter p(&image);QLinearGradient g(0,0,256,256);g.setColorAt(0,blue);g.setColorAt(1,bed);p.fillRect(image.rect(),g);
     p.drawImage(image.rect().adjusted(30,30,-30,-30),QImage(":/studio/ayaori.png"));}
    image.setText("Description","private EXIF");CHECK(image.save(cover));
    QFile junk(bad);CHECK(junk.open(QIODevice::WriteOnly));junk.write("not a JPEG");junk.close();
    auto edit=[&](auto change){
        int result=-1;
        w.activateWindow();w.setFocus();pump();
        QTimer::singleShot(0,&w,[&]{
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            result=change(d);
            if(result || d->isVisible())d->reject();
        });
        key(w,Qt::Key_F11);pump();return result;
    };
    CHECK(edit([&](QDialog* d){
        auto* show=d->findChild<QCheckBox*>("showInfo");
        CHECK(show && !show->isChecked());
        d->findChild<QLineEdit*>("infoTitle")->setText("夜の路線");
        CHECK(show->isChecked());
        d->findChild<QLineEdit*>("infoArtist")->setText("Аяори & Zoë");
        d->findChild<QLineEdit*>("infoAlbum")->setText("Night Shuttle");
        d->findChild<QLineEdit*>("infoAlbumArtist")->setText("Ayaori");
        d->findChild<QLineEdit*>("infoGenre")->setText("Future garage");
        d->findChild<QLineEdit*>("infoDate")->setText("2026");
        d->findChild<QSpinBox*>("infoTrack")->setValue(3);
        d->findChild<QSpinBox*>("infoTrackTotal")->setValue(8);
        d->findChild<QSpinBox*>("infoDisc")->setValue(1);
        d->findChild<QPlainTextEdit*>("infoNotes")->setPlainText("Private mix notes.\nKeep the lead dry.");
        CHECK(dropArt(*d,cover));CHECK(d->findChild<QPushButton*>("removeCover")->isEnabled());
        d->resize(480,655);pump();CHECK(d->grab().save(dir+"/info.png"));
        d->resize(412,460);pump();
        CHECK(d->findChild<QScrollArea*>()->horizontalScrollBar()->maximum()==0);
        CHECK(dropArt(*d,bad));CHECK(!d->findChild<QLabel*>("infoError")->isHidden());
        d->findChild<QPushButton*>("saveInfo")->click();return 0;
    })==0);
    const auto first=w.song.info;
    CHECK(first.showCard() && first.artist=="Аяори & Zoë" && first.cover.width()==256);
    CHECK(first.cover.png().find("private EXIF")==std::string::npos);
    w.undo();CHECK(w.song.info.empty());w.undo(true);CHECK(w.song.info==first);
    const bool jpeg=QImageReader::supportedImageFormats().contains("jpeg");
    if(jpeg && QImageWriter::supportedImageFormats().contains("jpeg")){
        const auto jpg=tmp.filePath("front.jpg");
        auto alt=image.scaled(160,113);CHECK(alt.save(jpg,"JPEG"));
        CHECK(edit([&](QDialog* d){
            CHECK(dropArt(*d,jpg));CHECK(d->findChild<QLabel*>("infoError")->isHidden());
            d->findChild<QPushButton*>("saveInfo")->click();return 0;
        })==0);
        CHECK(w.song.info.cover.width()==160 && w.song.info.cover.height()==113);
        CHECK(w.song.info.cover.png().starts_with("\x89PNG") && w.song.info.cover.png().find("private EXIF")==std::string::npos);
        w.undo();CHECK(w.song.info==first);
        std::puts("JPEG cover normalized to PNG without source metadata");
    }else if(!jpeg)std::puts("No JPEG decoder: PNG-only cover workflow");
    CHECK(edit([&](QDialog* d){
        d->findChild<QLineEdit*>("infoTitle")->clear();
        d->findChild<QPushButton*>("removeCover")->click();
        d->findChild<QPushButton*>("discardInfo")->click();return 0;
    })==0);
    CHECK(w.song.info==first);
    CHECK(w.saveAs(path));w.newProject();w.openFile(path);pump();CHECK(w.song.info==first);
    auto* card=w.findChild<QDialog*>("projectCard");
    CHECK(card && card->isVisible() && !card->isModal() && !QApplication::activeModalWidget());
    CHECK(card->findChild<QScrollArea*>()->verticalScrollBar()->maximum()==0);
    CHECK(card->grab().save(dir+"/card.png"));card->close();pump();
    CHECK(edit([&](QDialog* d){
        d->findChild<QPushButton*>("removeCover")->click();
        d->findChild<QCheckBox*>("showInfo")->click();
        d->findChild<QLineEdit*>("infoTitle")->setText("Another take");
        CHECK(!d->findChild<QCheckBox*>("showInfo")->isChecked());
        d->findChild<QPushButton*>("saveInfo")->click();return 0;
    })==0);
    CHECK(w.saveAs(path));w.openFile(path);pump();
    CHECK(!w.song.info.cover && !w.song.info.showCard());
    for(auto* item:w.findChildren<QDialog*>("projectCard"))CHECK(!item->isVisible());
    std::puts("Project Info F11: write, invalid replacement, undo/redo, open card, remove, opt out and reopen passed");
    return 0;
}
}
