// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "studio_finish.hpp"
#include "window.hpp"
#include "browser.hpp"
#include "library.hpp"
#include "plugin_guide.hpp"
#include <QApplication>
#include <QAudioDevice>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QListWidget>
#include <QKeyEvent>
#include <QMediaDevices>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>
#include <algorithm>

namespace ui {
namespace {
void quiet(QLabel* label){
    label->setWordWrap(true);
    label->setProperty("ayaoriCaption",1);
    auto palette=label->palette();palette.setColor(QPalette::WindowText,dim);label->setPalette(palette);
}
// Enter inserts a folder into the draft. It must not also invoke the
// dialog's default Apply action (and thereby bypass Cancel).
class FolderInput final : public QLineEdit {
    void keyPressEvent(QKeyEvent* key) override {
        QLineEdit::keyPressEvent(key);
        if(key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter)key->accept();
    }
};
struct LibraryPage final : QWidget {
    Folders& folders;
    Source source;
    QListWidget* list=new QListWidget;
    QLineEdit* path=new FolderInput;
    QLabel* notice=new QLabel;
    QPushButton* remove=new QPushButton("Remove");
    QCheckBox* system=nullptr;
    void refill(int index=0){
        list->clear();
        for(const auto& dir:folders.paths(source)){
            auto item=new QListWidgetItem(QDir::toNativeSeparators(dir),list);
            item->setSizeHint({0,32});
            item->setToolTip(item->text().toHtmlEscaped());
        }
        list->setCurrentRow(qMin(index,list->count()-1));
        remove->setEnabled(list->currentRow()>=0);
        notice->setText(list->count()?QString("%1 / %2 folders").arg(list->count()).arg(Folders::limit):
            "No custom folders");
        path->clear();
    }
    void addPath(const QString& dir){
        switch(folders.add(source,dir)){
        case FolderResult::Added:refill(list->count());break;
        case FolderResult::Invalid:notice->setText("Enter an absolute path or browse for a folder.");break;
        case FolderResult::Duplicate:notice->setText("That folder is already listed.");break;
        case FolderResult::Full:notice->setText("Remove a folder before adding another.");break;
        }
    }
    void reset(){
        while(folders.remove(source,0)){}
        if(system)system->setChecked(true);
        refill();
    }
    LibraryPage(Folders& draft,Source type,bool hasWorker):folders(draft),source(type){
        const bool plugins=type==Source::Plugins;
        setObjectName(plugins?"librarySettings":"sampleSettings");
        auto layout=column(this,18,8);
        if(plugins){
            system=new QCheckBox("Scan standard VST3 folders");
            system->setObjectName("systemVst3");system->setChecked(folders.systemVst3);
            auto paths=Folders::vst3Locations();
            for(auto& dir:paths)dir=QDir::toNativeSeparators(dir);
            system->setToolTip(paths.join("\n").toHtmlEscaped());
            system->setAccessibleDescription(paths.join("\n"));
            connect(system,&QCheckBox::toggled,this,[this](bool on){folders.systemVst3=on;});
            layout->addWidget(system);
        }
        auto top=row(bar(layout,34),0,8);
        label(top,plugins?"Custom plug-in folders":"Sample folders",ink,13,true);
        top->addStretch();
        auto browse=new QPushButton("Add folder…");browse->setObjectName(plugins?"browseRoot":"browseSampleRoot");
        top->addWidget(browse);
        remove->setToolTip("Stop scanning this folder without deleting its files");
        remove->setObjectName(plugins?"removeRoot":"removeSampleRoot");top->addWidget(remove);
        list->setObjectName(plugins?"libraryRoots":"sampleRoots");
        list->setAccessibleName(plugins?"Plug-in search folders":"Sample search folders");
        list->setTextElideMode(Qt::ElideMiddle);list->setMinimumHeight(76);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        layout->addWidget(list,1);
        auto line=row(bar(layout,34),0,6);
        path->setObjectName(plugins?"rootPath":"sampleRootPath");path->setClearButtonEnabled(true);
        path->setPlaceholderText("Paste a folder path");path->setAccessibleName("Folder path");
        line->addWidget(path,1);
        auto add=new QPushButton("Add");add->setObjectName(plugins?"addRoot":"addSampleRoot");line->addWidget(add);
        add->setEnabled(false);
        connect(path,&QLineEdit::textChanged,this,[add](const QString& text){add->setEnabled(!text.trimmed().isEmpty());});
        notice->setTextFormat(Qt::PlainText);notice->setStyleSheet("color:palette(highlight)");layout->addWidget(notice);
        auto note=new QLabel(!plugins?"Find WAV and SoundFont files in the browser’s Samples tab.":
            hasWorker?"Add the folder containing the extracted .ayplug or .vst3 bundle. Scanning never runs plug-ins.":
                      "Add the folder containing the extracted .ayplug bundle. Loading VST3 also requires the Studio worker.");
        quiet(note);layout->addWidget(note);
        if(plugins)layout->addWidget(pluginGuide());
        connect(list,&QListWidget::currentRowChanged,this,[this](int i){remove->setEnabled(i>=0);});
        connect(remove,&QPushButton::clicked,this,[this]{
            auto i=list->currentRow();if(folders.remove(source,i))refill(i);
        });
        connect(path,&QLineEdit::returnPressed,this,[this]{addPath(path->text());});
        connect(add,&QPushButton::clicked,this,[this]{addPath(path->text());});
        connect(browse,&QPushButton::clicked,this,[this]{
            auto title=source==Source::Plugins?"Add a plug-in folder":"Add a sample folder";
            auto chosen=QFileDialog::getExistingDirectory(this,title);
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
    form->setContentsMargins(18,20,18,18);form->setHorizontalSpacing(22);form->setVerticalSpacing(15);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return form;
}
QIcon chip(QColor color){
    QPixmap pix(16,16);pix.fill(Qt::transparent);
    QPainter p(&pix);p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(color);p.setPen(Qt::NoPen);p.drawRoundedRect(QRectF(1,1,14,14),3,3);
    return QIcon(pix);
}
}
void Window::applyPreferences(const Preferences& options) {
    auto wasPlaying=sound.playing();
    bool changed=sound.configure(options.outputId,options.bufferFrames);
    bool densityChanged=options.touch!=prefs.touch;
    const bool rootsChanged=options.folders!=prefs.folders;
    const bool initialSystemScan=!testing && !library->revision() && !library->scanning() && options.folders.systemVst3;
    if(options.theme!=prefs.theme || options.accent!=prefs.accent)
        applyTheme(options.theme,options.accent);
    prefs=options;
    if(rootsChanged||initialSystemScan){library->scan(prefs.folders);browser->refreshLocations();}
    if(densityChanged)applyDensity();
    if(changed && wasPlaying && !sound.start())
        error("The selected audio output is unavailable. Select another output in Preferences.");
    roll->ghost=prefs.ghosts;ghost->setChecked(prefs.ghosts);
    roll->step=1<<prefs.snap;gridSnap->setCurrentIndex(prefs.snap);
    roll->velocity=prefs.velocity;
    sync();
}
void Window::settings(SettingsPage initial){
    auto* modal=QApplication::activeModalWidget();
    QDialog d(modal && isAncestorOf(modal)?modal:this);
    d.setObjectName("preferences");d.setWindowTitle("Preferences");
    auto box=column(&d,14,12);
    auto pages=new QTabWidget;pages->setObjectName("preferencesTabs");
    pages->tabBar()->setObjectName("preferencesPages");pages->tabBar()->setDrawBase(false);
    box->addWidget(pages);
    auto audio=page(pages,"Audio");
    auto device=new Selector;device->setObjectName("output");
    device->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    device->setMinimumContentsLength(12);device->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    device->addItem("System default",QByteArray());
    if(!testing)for(const auto& item:QMediaDevices::audioOutputs())
        device->addItem(item.description(),item.id());
    if(device->findData(prefs.outputId)<0 && !prefs.outputId.isEmpty())
        device->addItem("Previously selected device (offline)",prefs.outputId);
    device->setCurrentIndex(std::max(0,device->findData(prefs.outputId)));
    audio->addRow("Output device",device);
    auto frames=new Selector;frames->setObjectName("buffer");
    for(auto count:Preferences::frameChoices)
        frames->addItem(QString("%1 frames   ·   %2 ms").arg(count).arg(1000.*count/Rate,0,'f',1),count);
    frames->setCurrentIndex(frames->findData(prefs.bufferFrames));
    frames->setToolTip("Requested duration at 48 kHz, not measured output latency");
    audio->addRow("Buffer request",frames);
    auto format=new QLabel("48 kHz  ·  Stereo");audio->addRow("Playback",format);
    auto audition=option(audio,"audition","Preview notes when editing",prefs.audition);
    auto startup=option(audio,"startupSound","Play startup sound",prefs.startupSound);
    auto jingleRow=new QWidget;
    auto jingleBox=row(jingleRow,0,6);
    auto jingle=new QLineEdit(prefs.startupWav);
    jingle->setObjectName("startupWav");jingle->setReadOnly(true);
    jingle->setPlaceholderText("Ayaori sound");jingle->setAccessibleName("Startup WAV");
    jingle->setToolTip(prefs.startupWav);
    auto chooseJingle=new QPushButton("Browse…"),defaultJingle=new QPushButton("Default");
    jingleBox->addWidget(jingle,1);jingleBox->addWidget(chooseJingle);jingleBox->addWidget(defaultJingle);
    audio->addRow("Startup WAV",jingleRow);
    jingleRow->setEnabled(startup->isChecked());
    connect(startup,&QCheckBox::toggled,jingleRow,&QWidget::setEnabled);
    connect(jingle,&QLineEdit::textChanged,jingle,&QLineEdit::setToolTip);
    connect(defaultJingle,&QPushButton::clicked,jingle,&QLineEdit::clear);
    connect(chooseJingle,&QPushButton::clicked,&d,[&]{
        const auto path=QFileDialog::getOpenFileName(&d,"Choose a startup sound",jingle->text(),"PCM WAV (*.wav)");
        if(!path.isEmpty())jingle->setText(path);
    });
    auto hint=new QLabel("The driver may adjust the buffer. Set the export rate in File → Export.");
    quiet(hint);audio->addRow(hint);
    auto editing=page(pages,"Editing");
    auto bpm=number(editing,"defaultBpm","New project tempo",60,200,prefs.initialBpm);
    bpm->setSuffix(" BPM");
    auto snap=new Selector;snap->setObjectName("snap");snap->addItems({"1/16","1/8","1/4","1/2"});
    snap->setCurrentIndex(prefs.snap);editing->addRow("Snap",snap);
    auto labels=new Selector;labels->setObjectName("noteLabels");
    labels->setAccessibleName("Note names");
    labels->setToolTip("Spelling only. MIDI pitches, highlight and snap stay unchanged.");
    labels->addItems({"Automatic · follow scale","Sharps · C♯","Flats · D♭"});
    labels->setCurrentIndex(int(prefs.noteLabels));editing->addRow("Note names",labels);
    auto velocity=number(editing,"velocity","Note velocity",1,127,prefs.velocity);
    auto ghosts=option(editing,"ghosts","Show ghost notes",prefs.ghosts);
    auto touch=option(editing,"touch","Larger controls for touch",prefs.touch);
    Folders draft=prefs.folders;
    const bool hasWorker=QFileInfo(vstWorkerPath()).isExecutable();
    auto plugins=new LibraryPage(draft,Source::Plugins,hasWorker);
    auto samples=new LibraryPage(draft,Source::Samples,hasWorker);
    pages->addTab(plugins,"Plug-ins");pages->addTab(samples,"Samples");
    auto appearance=page(pages,"Theme");
    auto theme=new Selector;theme->setObjectName("theme");
    for(const auto& item:firstRunThemes())theme->addItem(item.name,int(item.value));
    if(prefs.theme==Theme::Olive)theme->addItem(studioFinish(Theme::Olive).theme.name,int(Theme::Olive));
    theme->setCurrentIndex(theme->findData(int(prefs.theme)));appearance->addRow("Theme",theme);
    auto accent=new Selector;accent->setObjectName("accent");
    accent->addItems({"Theme default","Amber","Sky","Mint","Lilac","Rose"});
    for(int i=0;i<accent->count();++i)
        accent->setItemIcon(i,chip(themeAccent(prefs.theme,Accent(i))));
    accent->setCurrentIndex(int(prefs.accent));appearance->addRow("Accent",accent);
    auto themeHint=new QLabel("Changes preview immediately. Cancel restores your previous colors.");
    quiet(themeHint);appearance->addRow(themeHint);
    auto preview=[&]{
        const auto id=Theme(theme->currentData().toInt());
        for(int i=0;i<accent->count();++i)accent->setItemIcon(i,chip(themeAccent(id,Accent(i))));
        applyTheme(id,Accent(accent->currentIndex()));
    };
    connect(theme,&QComboBox::currentIndexChanged,&d,preview);
    connect(accent,&QComboBox::currentIndexChanged,&d,preview);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::RestoreDefaults);
    auto save=buttons->button(QDialogButtonBox::Ok);
    auto reset=buttons->button(QDialogButtonBox::RestoreDefaults);
    reset->setText("Reset page");
    auto folderPage=[&]{return pages->currentWidget()==plugins || pages->currentWidget()==samples;};
    auto updateAction=[&]{
        save->setText(folderPage()?"Apply and rescan":"Save");
        save->setObjectName(folderPage()?"scanRoots":"saveOptions");
    };
    connect(pages,&QTabWidget::currentChanged,&d,updateAction);
    pages->setCurrentIndex(int(initial));
    updateAction();
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    connect(reset,&QAbstractButton::clicked,&d,[&]{
        Preferences p;
        auto tab=pages->currentWidget();
        if(tab==plugins)plugins->reset();
        else if(tab==samples)samples->reset();
        else if(tab==audio->parentWidget()){
            device->setCurrentIndex(0);frames->setCurrentIndex(frames->findData(p.bufferFrames));
            audition->setChecked(p.audition);startup->setChecked(p.startupSound);jingle->clear();
        }else if(tab==editing->parentWidget()){
            touch->setChecked(p.touch);snap->setCurrentIndex(p.snap);velocity->setValue(p.velocity);
            labels->setCurrentIndex(int(p.noteLabels));
            bpm->setValue(p.initialBpm);ghosts->setChecked(p.ghosts);
        }else{theme->setCurrentIndex(theme->findData(int(p.theme)));accent->setCurrentIndex(int(p.accent));}
    });
    box->addWidget(buttons);d.resize(574,406);
    for(auto* b:d.findChildren<QPushButton*>()){b->setAutoDefault(false);b->setDefault(false);}
    auto revert=[&]{
        if(int(prefs.theme)!=theme->currentData().toInt()||int(prefs.accent)!=accent->currentIndex())
            applyTheme(prefs.theme,prefs.accent);
    };
    if(d.exec()!=QDialog::Accepted){revert();return;}
    Preferences next=prefs;next.folders=draft;
    next.outputId=device->currentData().toByteArray();next.bufferFrames=frames->currentData().toInt();
    next.startupSound=startup->isChecked();next.startupWav=jingle->text();
    next.audition=audition->isChecked();next.snap=snap->currentIndex();next.initialBpm=bpm->value();
    next.touch=touch->isChecked();next.theme=Theme(theme->currentData().toInt());next.accent=Accent(accent->currentIndex());
    next.noteLabels=NoteLabels(labels->currentIndex());
    next.velocity=velocity->value();next.ghosts=ghosts->isChecked();
    if(!writePreferences(settingsPath,next)){
        revert();error("Cannot safely save preferences. Check access or move the incompatible preferences file first.");return;
    }
    const bool force=folderPage() && prefs.folders==next.folders;
    applyPreferences(next);
    if(force)library->scan(next.folders);
}
}
