// SPDX-License-Identifier: GPL-3.0-only
// One workflow through the real browser, save sheet, moved project and
// relinked sources. All data is synthetic; no profile or audio device needed.
#include "window.hpp"
#include "browser.hpp"
#include "project_browser.hpp"
#include "smoke_input.hpp"
#include "src/devices/factory_bank.hpp"
#include <QCheckBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <algorithm>

namespace ui {
namespace {
using workflow::pump;
bool until(auto ready){
    QElapsedTimer timer;timer.start();
    while(!ready() && timer.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
    return ready();
}
QByteArray contents(const QString& name) {
    QFile f(name);
    return f.open(QIODevice::ReadOnly)?f.readAll():QByteArray{};
}
// Exercise the actual Locate action, including its modal chooser. An
// empty path cancels. Selecting the wrong content must not modify the Song.
bool chooseMissing(QDialog* sheet,const QString& type,const QString& path){
    if(!sheet || !sheet->isVisible())return false;
    auto* tree=sheet->findChild<QTreeWidget*>("missingItems");
    auto* button=sheet->findChild<QPushButton*>("relinkMissing");
    if(!tree || !button)return false;
    const auto rows=tree->findItems(type,Qt::MatchExactly,0);
    if(rows.size()!=1)return false;
    tree->setCurrentItem(rows.front());
    if(!button->isEnabled())return false;
    QObject lifetime;
    bool chosen=false;
    QTimer::singleShot(0,&lifetime,[&]{
        QPointer<QFileDialog> dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
        if(!dialog)return;
        if(path.isEmpty()){dialog->reject();chosen=true;return;}
        dialog->selectFile(path);
        static_cast<QDialog*>(dialog.data())->accept();
        chosen=!dialog || dialog->result()==QDialog::Accepted;
        if(dialog && dialog->isVisible())dialog->reject();
    });
    button->click();pump();
    return chosen;
}
std::vector<float> leadIn(const Song& song) {
    auto plan=std::make_unique<Plan>(compile(song,Rate));
    std::vector<float> frames(2*Rate);
    render(*plan,0,Rate,frames.data());
    return frames;
}
bool firstSave(Window& w,const QString& parent,const QString& name,const QString& screenshot){
    bool clicked=false;
    w.activateWindow();w.setFocus();pump();
    QObject lifetime;
    QTimer::singleShot(0,&lifetime,[&]{
        QPointer<QDialog> dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!dlg)return;
        auto* title=dlg->findChild<QLineEdit*>("projectName");
        auto* root=dlg->findChild<QLineEdit*>("projectParent");
        auto* collect=dlg->findChild<QCheckBox*>("projectCollect");
        auto* save=dlg->findChild<QPushButton*>("saveProjectFolder");
        if(title && root && collect && save){
            title->setText(name);root->setText(parent);
            if(!collect->isChecked())collect->click();
            pump();
            if(save->isEnabled() && dlg->grab().save(screenshot)){
                clicked=true;
                save->click();
            }
        }
        if(dlg && dlg->isVisible())dlg->reject();
    });
    key(w,Qt::Key_S,Qt::ControlModifier);pump();
    return clicked && w.file==QDir(parent).filePath(name+"/"+name+".ayaori") && w.saved==w.song;
}
}
int projectTransferSmoke(const QString& dir) {
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto source=tmp.filePath("Library");
    CHECK(QDir().mkdir(source));
    const auto wav=source+"/Голос.wav",sf=source+"/Concert.sf2";
    {
        auto plan=std::make_unique<Plan>(compile(demo(),Rate));plan->frames=Rate/2;
        writeWav(*plan,pathOf(wav));
        auto bank=devices::factoryBank();
        const std::string text="Thread Studies";
        auto title=std::search(bank.begin(),bank.end(),text.begin(),text.end());
        CHECK(title!=bank.end());*title='M';
        QFile f(sf);CHECK(f.open(QIODevice::WriteOnly));
        CHECK(f.write(reinterpret_cast<const char*>(bank.data()),bank.size())==qint64(bank.size()));
    }
    const auto raw=contents(wav),bank=contents(sf);
    CHECK(!raw.isEmpty() && !bank.isEmpty());
    auto window=std::make_unique<Window>(true,tmp.filePath("author.json"),tmp.path());
    auto& w=*window;
    w.resize(1440,900);w.show();w.activateWindow();pump();
    auto initial=std::make_unique<Song>(Song::blank());
    for(int i:{0,1,2,3})CHECK(initial->activate(i));
    auto font=devices::SoundFont::load(pathOf(sf));
    const auto& patch=font->presets().back();
    initial->rack.instruments[2]={true,font,patch.bank,patch.program};
    auto& audio=initial->tracks[0].sample;
    initial->tracks[0].name="Take";
    audio={readSourceWav(pathOf(wav)),60,101,Rate/2-47,AudioRegion{}};
    audio.region->tick=Step;audio.region->repeats=3;
    audio.region->fades[0]={1600,12,true};
    initial->tracks[3].sample=audio.sampler();
    auto& notes=initial->tracks[1].clips[0];
    const auto id=notes.id;
    notes.notes.push_back({initial->nextId++,0,PPQ,60,97});
    CHECK(assets::placePattern(*initial,id,2,0)==0);
    const auto tempo=initial->place(Tempo,0,PPQ*4,1);
    CHECK(tempo && assets::detachAutomation(*initial,tempo));
    CHECK(initial->valid());
    const auto reference=leadIn(*initial);
    CHECK(std::any_of(reference.begin(),reference.end(),[](float x){return x!=0.f;}));
    w.load(*initial);pump();
    const QString title="Соло 夜";
    CHECK(firstSave(w,tmp.path(),title,dir+"/transfer-save.png"));
    const auto written=contents(w.file);
    CHECK(!written.isEmpty() && !written.contains(tmp.path().toUtf8()));
    const auto fileName=title+".ayaori";
    const auto destination=tmp.filePath("Transferred");
    const auto project=destination+"/"+fileName;
    w.newProject();pump();
    CHECK(QDir().rename(source,tmp.filePath("Offline")));
    CHECK(QDir().rename(tmp.filePath(title),destination));
    // Use a second, clean profile. A machine-specific registry cannot be
    // responsible for the restored notes, PCM, SoundFont or project media.
    window.reset();pump();
    auto recipient=std::make_unique<Window>(true,tmp.filePath("recipient.json"),tmp.path());
    auto& r=*recipient;
    r.resize(1440,900);r.show();r.activateWindow();r.openFile(project);pump();
    CHECK(r.file==project && r.song.valid() && leadIn(r.song)==reference);
    CHECK(!r.missingSoundFont(2) && !r.song.tracks[0].sample.data->source.missing);
    CHECK(r.song.tracks[0].sample.data==r.song.tracks[3].sample.data);
    CHECK(r.song.retainedAutomation.size()==1 && r.song.retainedAutomation.front().id==tempo);
    CHECK(!r.findChild<QDialog*>("missingAssets"));
    auto* tabs=r.browser->findChild<QTabBar*>("browserPages");
    CHECK(tabs && tabs->isVisible() && tabs->count()==4 && tabs->tabText(3)=="Project");
    tap(tabs,tabs->tabRect(3).center());pump();
    auto* page=r.browser->project;
    CHECK(page->isVisible() && page->items.size()==1 && page->items[0].uses==2 && page->items[0].samplers==1);
    tap(page->kinds,page->kinds->tabRect(ProjectBrowser::Patterns).center());pump();
    CHECK(page->items.size()==1 && page->items[0].id==id && page->items[0].uses==2);
    auto* list=page->list;
    tap(list->viewport(),list->visualItemRect(list->item(0)).center());pump();
    key(*list,Qt::Key_D,Qt::ControlModifier);pump();
    CHECK(r.song.retainedPatterns.size()==1 && page->items.size()==2);
    const int duplicate=r.song.retainedPatterns[0].clip.id;
    CHECK(duplicate!=id && page->items[1].id==duplicate && !page->items[1].uses);
    CHECK(list->currentRow()==1);
    key(*list,Qt::Key_Return);pump();CHECK(r.mode==View::Arrange);
    r.undo();pump();CHECK(r.song.retainedPatterns.empty() && page->items.size()==1);
    r.undo(true);pump();CHECK(r.song.retainedPatterns.size()==1 && page->items.size()==2);
    CHECK(leadIn(r.song)==reference);
    CHECK(r.grab().save(dir+"/transfer-project.png"));
    CHECK(r.save());r.newProject();r.openFile(project);pump();
    CHECK(r.song.retainedPatterns.size()==1 && r.song.retainedPatterns[0].clip.id==duplicate);
    CHECK(r.song.tracks[1].clips[0].sourceId()==id && r.song.tracks[2].clips[0].sourceId()==id);
    const auto copied=storage::localFile(pathOf(project),audio.data->source.sha256,false);
    const auto copiedFont=storage::localFile(pathOf(project),font->digest(),true);
    const auto relinked=tmp.filePath("Repaired.wav"),relinkedFont=tmp.filePath("Repaired.sf2");
    r.newProject();pump();
    std::filesystem::rename(copied,pathOf(relinked));
    std::filesystem::rename(copiedFont,pathOf(relinkedFont));
    r.openFile(project);pump();
    auto missing=[&]{return r.findChild<QDialog*>("missingAssets");};
    CHECK(until([&]{return missing() && missing()->isVisible();}));
    CHECK(!missing()->isModal() && !QApplication::activeModalWidget());
    CHECK(r.findChildren<QDialog*>("missingAssets").size()==1);
    const auto* tree=missing()->findChild<QTreeWidget*>("missingItems");
    CHECK(tree && tree->topLevelItemCount()==2);
    CHECK(r.song.tracks[0].sample.data->source.missing && r.song.tracks[3].sample.data->source.missing);
    CHECK(r.song.tracks[0].sample.region==audio.region && r.missingSoundFont(2));
    CHECK(missing()->grab().save(dir+"/transfer-missing.png"));
    missing()->close();pump();
    r.resize(900,580);r.prefs.touch=true;r.applyDensity();pump();
    tap(page->kinds,page->kinds->tabRect(ProjectBrowser::Audio).center());pump();
    CHECK(r.grab().save(dir+"/transfer-offline-touch.png"));
    r.showMissingAssets();pump();
    auto before=std::make_unique<Song>(r.song);
    CHECK(chooseMissing(missing(),"WAV",{}));
    CHECK(chooseMissing(missing(),"SF2",{}));
    CHECK(r.song==*before);
    // Two well-formed same-name decoys: the PCM differs by one byte and
    // the bank has a different title. Matching by filename is not enough.
    CHECK(QDir().mkdir(source));
    auto other=raw;
    other[other.size()-1]=char(other.back()^1);
    {
        QFile f(wav);CHECK(f.open(QIODevice::WriteOnly) && f.write(other)==other.size());
        const auto data=devices::factoryBank();
        QFile g(sf);CHECK(g.open(QIODevice::WriteOnly));
        CHECK(g.write(reinterpret_cast<const char*>(data.data()),data.size())==qint64(data.size()));
    }
    CHECK(chooseMissing(missing(),"WAV",wav));
    CHECK(r.song==*before && r.status->text().contains("does not match"));
    CHECK(chooseMissing(missing(),"SF2",sf));
    CHECK(r.song==*before && r.status->text().contains("does not match"));
    CHECK(chooseMissing(missing(),"WAV",relinked));
    CHECK(!r.song.tracks[0].sample.data->source.missing && r.song.tracks[0].sample.data==r.song.tracks[3].sample.data);
    CHECK(missing() && missing()->isVisible() && r.missingSoundFont(2));
    CHECK(chooseMissing(missing(),"SF2",relinkedFont));
    CHECK(!missing() && !r.missingSoundFont(2) && leadIn(r.song)==reference);
    r.undo();pump();CHECK(r.missingSoundFont(2) && !r.song.tracks[0].sample.data->source.missing);
    r.undo();pump();CHECK(r.song==*before);
    r.undo(true);r.undo(true);pump();
    CHECK(leadIn(r.song)==reference && r.save());
    r.newProject();r.openFile(project);pump();
    CHECK(r.file==project && !r.missingSoundFont(2) && !r.song.tracks[0].sample.data->source.missing);
    CHECK(r.song.tracks[0].sample.region==audio.region && leadIn(r.song)==reference);
    CHECK(contents(relinked)==raw && contents(relinkedFont)==bank);
    CHECK(!missing() || !missing()->isVisible());
    std::puts("Portable session: two profiles, moved WAV + shared sampler + SF2, linked and independent patterns, retained automation, missing list, cancel / reject / relink / undo, repeated save and PCM passed");
    return 0;
}
}
