// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "browser.hpp"
#include "library.hpp"
#include <QFileDialog>
#include <QDir>
#include <QListWidget>
#include <QAudioDevice>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMediaDevices>
#include <QPushButton>
#include <QTabWidget>
#include <algorithm>
#include <array>

namespace ui {
namespace {

struct LibraryPage final : QWidget {
    Folders folders;
    QComboBox* pick=new QComboBox;
    QListWidget* list=new QListWidget;
    QLineEdit* path=new QLineEdit;
    QLabel* notice=new QLabel;
    QPushButton* remove=new QPushButton("Remove");
    bool rescan=false;
    Source source() const {return pick->currentIndex()==0?Source::Plugins:Source::Samples;}
    void refill(int index=0){
        list->clear();
        for(const auto& dir:folders.paths(source())){
            auto item=new QListWidgetItem(QDir::toNativeSeparators(dir),list);
            item->setSizeHint({0,32});
            item->setToolTip(item->text().toHtmlEscaped());
        }
        list->setCurrentRow(qMin(index,list->count()-1));
        remove->setEnabled(list->currentRow()>=0);
        notice->setText(list->count()?QString::number(list->count())+" of "+QString::number(Folders::limit)+" folders":
            "No folders added. Built-in devices are always available.");
        path->clear();
    }
    void addPath(const QString& dir){
        switch(folders.add(source(),dir)){
        case FolderResult::Added:refill(list->count());break;
        case FolderResult::Invalid:notice->setText("Enter an absolute path or browse for a folder.");break;
        case FolderResult::Duplicate:notice->setText("That folder is already listed.");break;
        case FolderResult::Full:notice->setText("Remove a folder before adding another.");break;
        }
    }
    LibraryPage(QDialog& dialog,const Folders& initial):folders(initial){
        setObjectName("librarySettings");
        auto layout=column(this,15,8);
        auto top=row(bar(layout,36),0,7);
        pick->setObjectName("sourceType");pick->setAccessibleName("Library source");
        pick->addItems({"Plug-in folders","Sample folders"});top->addWidget(pick,1);
        remove->setObjectName("removeRoot");top->addWidget(remove);
        list->setObjectName("libraryRoots");list->setAccessibleName("Search folders");
        list->setTextElideMode(Qt::ElideMiddle);list->setMinimumHeight(78);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setStyleSheet("QListWidget{background:#191c20;border:1px solid #111419}"
                            "QListWidget::item{padding-left:8px}QListWidget::item:selected{background:#3d484e;color:#eef0f3}");
        layout->addWidget(list,1);
        auto line=row(bar(layout,36),0,6);
        path->setObjectName("rootPath");path->setClearButtonEnabled(true);
        path->setPlaceholderText("Paste a folder path");path->setAccessibleName("Folder path");
        line->addWidget(path,1);
        auto add=new QPushButton("Add");add->setObjectName("addRoot");line->addWidget(add);
        auto browse=new QPushButton("Browse…");browse->setObjectName("browseRoot");line->addWidget(browse);
        notice->setTextFormat(Qt::PlainText);notice->setStyleSheet("color:#ffb85a");layout->addWidget(notice);
        auto foot=row(bar(layout,48),0,10);
        auto note=new QLabel("Subfolders are included. Scanning does not run plug-ins.");
        note->setStyleSheet("color:#aab1bb");note->setWordWrap(true);foot->addWidget(note,1);
        auto scan=new QPushButton("Apply and rescan");scan->setObjectName("scanRoots");foot->addWidget(scan);
        connect(scan,&QPushButton::clicked,this,[this,&dialog]{rescan=true;dialog.accept();});
        connect(pick,&QComboBox::currentIndexChanged,this,[this]{refill();});
        connect(list,&QListWidget::currentRowChanged,this,[this](int i){remove->setEnabled(i>=0);});
        connect(remove,&QPushButton::clicked,this,[this]{
            auto i=list->currentRow();if(folders.remove(source(),i))refill(i);
        });
        connect(path,&QLineEdit::returnPressed,this,[this]{addPath(path->text());});
        connect(add,&QPushButton::clicked,this,[this]{addPath(path->text());});
        connect(browse,&QPushButton::clicked,this,[this]{
            auto chosen=QFileDialog::getExistingDirectory(this,"Add a search folder");
            if(!chosen.isEmpty())addPath(chosen);
        });
        refill();
    }
};
QCheckBox* option(QFormLayout* form,const QString& id,const QString& title,bool value){
    auto checkbox=new QCheckBox(title);checkbox->setObjectName(id);
    checkbox->setChecked(value);form->addRow(checkbox);return checkbox;
}
QSpinBox* number(QFormLayout* form,const QString& id,const QString& title,int lo,int hi,int value){
    auto b=new QSpinBox;b->setObjectName(id);b->setRange(lo,hi);b->setValue(value);
    form->addRow(title,b);return b;
}
QFormLayout* page(QTabWidget* pages,const QString& name){
    auto p=new QWidget;pages->addTab(p,name);
    auto form=new QFormLayout(p);
    form->setContentsMargins(18,18,18,18);form->setHorizontalSpacing(22);form->setVerticalSpacing(15);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return form;
}
}
void Window::applyPreferences(const Preferences& options) {
    auto wasPlaying=sound.playing();
    bool changed=sound.configure(options.outputId,options.bufferFrames);
    bool densityChanged=options.touch!=prefs.touch;
    const bool rootsChanged=options.folders!=prefs.folders;
    prefs=options;
    if(rootsChanged){library->scan(prefs.folders);browser->refreshLocations();}
    if(densityChanged)applyDensity();
    if(changed && wasPlaying && !sound.start())
        status->setText("The selected audio output is unavailable. Select another output in Preferences.");
    roll->ghost=prefs.ghosts;ghost->setChecked(prefs.ghosts);
    roll->step=1<<prefs.snap;gridSnap->setCurrentIndex(prefs.snap);
    roll->velocity=prefs.velocity;
    status->setVisible(prefs.hints);
    sync();
}
void Window::settings(bool openLibrary){
    QDialog d(this);d.setObjectName("preferences");d.setWindowTitle("Preferences");
    auto box=column(&d,16,14);
    auto pages=new QTabWidget;box->addWidget(pages);
    auto audio=page(pages,"Audio");
    auto device=new QComboBox;device->setObjectName("output");
    device->addItem("System default",QByteArray());
    if(!testing)for(const auto& item:QMediaDevices::audioOutputs())
        device->addItem(item.description(),item.id());
    if(device->findData(prefs.outputId)<0 && !prefs.outputId.isEmpty())
        device->addItem("Previously selected device (offline)",prefs.outputId);
    device->setCurrentIndex(std::max(0,device->findData(prefs.outputId)));
    audio->addRow("Output",device);
    auto frames=new QComboBox;frames->setObjectName("buffer");
    for(auto count:Preferences::frameChoices)frames->addItem(QString::number(count)+" frames",count);
    frames->setCurrentIndex(frames->findData(prefs.bufferFrames));
    audio->addRow("Buffer request",frames);
    auto format=new QLabel("48 kHz  •  Stereo");audio->addRow("Playback",format);
    auto hint=new QLabel("The audio driver may choose a different buffer size. Export settings are independent.");
    hint->setWordWrap(true);hint->setStyleSheet("color:#aab1bb;");audio->addRow(hint);
    auto audition=option(audio,"audition","Preview notes when editing",prefs.audition);
    auto editing=page(pages,"Editing");
    auto bpm=number(editing,"defaultBpm","New project tempo",60,200,prefs.initialBpm);
    bpm->setSuffix(" BPM");
    auto snap=new QComboBox;snap->setObjectName("snap");snap->addItems({"1/16","1/8","1/4","1/2"});
    snap->setCurrentIndex(prefs.snap);editing->addRow("Snap",snap);
    auto velocity=number(editing,"velocity","Note velocity",1,127,prefs.velocity);
    auto ghosts=option(editing,"ghosts","Show ghost notes",prefs.ghosts);
    auto hints=option(editing,"hints","Show workflow hints",prefs.hints);
    auto touch=option(editing,"touch","Touch layout • larger targets, one editor at a time",prefs.touch);
    auto sources=new LibraryPage(d,prefs.folders);
    pages->addTab(sources,"Library");
    if(openLibrary)pages->setCurrentWidget(sources);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::RestoreDefaults);
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults),&QAbstractButton::clicked,&d,[&]{
        Preferences p;sources->folders={};sources->refill();touch->setChecked(p.touch);device->setCurrentIndex(0);frames->setCurrentIndex(frames->findData(p.bufferFrames));
        audition->setChecked(p.audition);snap->setCurrentIndex(p.snap);velocity->setValue(p.velocity);
        bpm->setValue(p.initialBpm);hints->setChecked(p.hints);ghosts->setChecked(p.ghosts);
    });
    box->addWidget(buttons);d.resize(568,429);
    for(auto* b:d.findChildren<QPushButton*>()){b->setAutoDefault(false);b->setDefault(false);}
    if(d.exec()!=QDialog::Accepted)return;
    Preferences next;next.folders=sources->folders;
    next.outputId=device->currentData().toByteArray();next.bufferFrames=frames->currentData().toInt();
    next.audition=audition->isChecked();next.snap=snap->currentIndex();next.initialBpm=bpm->value();
    next.touch=touch->isChecked();
    next.velocity=velocity->value();next.ghosts=ghosts->isChecked();next.hints=hints->isChecked();
    if(!writePreferences(settingsPath,next)){
        error("Cannot safely save preferences. Check access or move the incompatible preferences file first.");return;
    }
    const bool force=sources->rescan && prefs.folders==next.folders;
    applyPreferences(next);
    if(force)library->scan(next.folders);
}
}
