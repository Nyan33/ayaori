// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
#include "ay_host.hpp"
#include "export.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QtConcurrentRun>

namespace ui {
namespace {
struct ExportDialog final:QDialog{
    using QDialog::QDialog;
    ExportMonitor progress;
    bool running=false;
    void reject() override{
        if(running)progress.cancel.store(true);
        else QDialog::reject();
    }
};
}
void Window::exportFile(){
    const int count=song.trackCount();
    if (!count) {status->setText("Add an instrument track before exporting.");return;}
    ExportDialog d(this);d.setObjectName("exportDialog");d.setWindowTitle("Export");
    auto box=column(&d,20,13);
    auto title=label(box,"Export audio",ink,17,true);
    auto panel=new QWidget;box->addWidget(panel);
    auto inner=column(panel,0,12);
    auto form=new QFormLayout;form->setHorizontalSpacing(18);form->setVerticalSpacing(10);inner->addLayout(form);
    auto combo=[&](QString id,QString title){
        auto c=new Selector;c->setObjectName(id);c->setAccessibleName(title);
        form->addRow(title,c);return c;
    };
    // Keep the slot number and the pattern suffix visible even for long
    // imported labels. This changes presentation only, not the export name.
    auto namedChoice=[](QComboBox* box,const QString& full,int id){
        const auto text=box->fontMetrics().elidedText(full,Qt::ElideMiddle,245);
        box->addItem(text,id);
        if(text!=full){
            const int row=box->count()-1;
            box->setItemData(row,full,Qt::AccessibleTextRole);
            box->setItemData(row,"<qt>"+full.toHtmlEscaped()+"</qt>",Qt::ToolTipRole);
        }
    };
    auto source=combo("source","Source");
    auto populateSources=[&](bool midi){
        source->addItem(midi?"All note tracks":"Master mix",int(Bus::Mix));
        if(!midi)source->addItem("All tracks as stems",int(Bus::Stems));
        for(int i=0;i<MaxTracks;++i)if(song.tracks[i].active)
            namedChoice(source,QString("%1  ·  %2").arg(i+1,2,10,QChar('0')).arg(trackTitle(i)),i);
    };
    populateSources(false);
    auto format=combo("format","Format");
    format->addItems({"WAV   ·   16-bit PCM","WAV   ·   24-bit PCM","WAV   ·   32-bit float","MIDI   ·   Type 1"});
    format->setCurrentIndex(1);
    auto rate=combo("sampleRate","Sample rate");
    rate->addItem("44.1 kHz",44100);rate->addItem("48 kHz",48000);rate->addItem("96 kHz",96000);
    rate->setCurrentIndex(1);
    auto channels=combo("channels","Channels");
    channels->addItem("Stereo",2);channels->addItem("Mono",1);
    auto range=combo("range","Range");
    range->addItem("Entire arrangement",0);
    const auto& tr=song.tracks[track];
    if(tr.active && tr.visibleStart(slot)<tr.end(slot))namedChoice(range,"Span of "+trackTitle(track)+(slot?" B":" A"),1);
    range->addItem("Custom bars",2);
    if(song.cycle!=Cycle{})range->addItem("Loop region",3);
    auto bars=new QWidget;auto barLine=row(bars,0,10);
    auto from=new QSpinBox;auto to=new QSpinBox;
    from->setObjectName("firstBar");to->setObjectName("lastBar");
    const int lastBar=song.meter.position(song.endTick()-1).bar;
    const int maxBar=song.meter.position(MaxSongTicks-1).bar;
    from->setRange(1,maxBar);to->setRange(1,maxBar);to->setValue(lastBar);
    from->setAccessibleName("First bar");to->setAccessibleName("Last bar, inclusive");
    barLine->addWidget(from,1);label(barLine,"through",dim);barLine->addWidget(to,1);
    form->addRow("Bars",bars);form->setRowVisible(bars,false);
    auto hint=label(inner,{},dim,12);hint->setWordWrap(true);
    auto fileRow=new QHBoxLayout;fileRow->setSpacing(6);inner->addLayout(fileRow);
    auto path=new QLineEdit;path->setObjectName("destination");path->setAccessibleName("Export destination");
    path->setClearButtonEnabled(true);fileRow->addWidget(path,1);
    auto dir=file.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::MusicLocation):QFileInfo(file).absolutePath();
    if(!QDir(dir).exists())dir=QDir::homePath();
    const QString name=file.isEmpty()?"Untitled":QFileInfo(file).completeBaseName();
    auto specs=[&]{
        ExportSpec options;options.end=song.endTick();
        options.encoding=Encoding(format->currentIndex());options.source=Bus(source->currentData().toInt());
        options.rate=rate->currentData().toInt();options.channels=channels->currentData().toInt();
        if(range->currentData().toInt()==1){options.first=tr.visibleStart(slot);options.end=tr.end(slot);}
        if(range->currentData().toInt()==2){
            options.first=song.meter.tick({from->value(),1,0});
            options.end=to->value()==maxBar?MaxSongTicks:song.meter.tick({to->value()+1,1,0});
        }
        if(range->currentData().toInt()==3){options.first=song.cycle.first;options.end=song.cycle.end;}
        return options;
    };
    auto midi=[&]{return format->currentIndex()==int(Encoding::Midi1);};
    auto extension=[&]()->QString{return midi()?".mid":".wav";};
    auto defaultName=[&]{
        auto opts=specs();
        if(opts.source==Bus::Stems)return name+" - Stems";
        return (int(opts.source)<0?name:name+" - "+QString::fromStdString(stemLabel(song,int(opts.source))))+extension();
    };
    auto destination=[&]{
        auto current=path->text().trimmed();
        if(current.isEmpty())current=defaultName();
        if(QDir::isRelativePath(current))current=QDir(dir).absoluteFilePath(current);
        if(specs().source!=Bus::Stems&&!current.endsWith(extension(),Qt::CaseInsensitive))current+=extension();
        return QDir::cleanPath(QDir::fromNativeSeparators(current));
    };
    button(fileRow,G::Folder,"Choose destination",[&]{
        QString choice;
        if(specs().source==Bus::Stems){
            auto home=QFileDialog::getExistingDirectory(&d,"Parent folder for the new stems folder",dir);
            if(!home.isEmpty())choice=QDir(home).filePath(defaultName());
        }else choice=QFileDialog::getSaveFileName(&d,midi()?"Export MIDI":"Export WAV",destination(),
                                                   midi()?"MIDI sequence (*.mid)":"WAVE audio (*.wav)",
                                                   nullptr,QFileDialog::DontConfirmOverwrite);
        if(!choice.isEmpty())path->setText(QDir::toNativeSeparators(choice));
    });
    auto summary=label(box,{},amber,12,true,true);summary->setObjectName("rangeSummary");
    auto errorLine=label(box,{},red,12);errorLine->hide();errorLine->setWordWrap(true);
    auto progress=new QProgressBar;progress->setRange(0,1000);progress->hide();box->addWidget(progress);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    box->addWidget(buttons);
    auto go=buttons->button(QDialogButtonBox::Save);go->setObjectName("render");
    go->setMinimumWidth(go->fontMetrics().horizontalAdvance("Export stems")+36);
    path->setToolTip("File names without a folder are saved in "+QDir::toNativeSeparators(dir));
    auto update=[&]{
        auto opts=specs();
        bool stems=opts.source==Bus::Stems;
        for(auto* c:{source,range})c->setToolTip(c->currentData(Qt::ToolTipRole).toString());
        form->setRowVisible(bars,range->currentData().toInt()==2);
        form->setRowVisible(rate,!midi());form->setRowVisible(channels,!midi());
        title->setText(midi()?"Export MIDI":"Export audio");
        auto map=timeline(song,opts.rate,opts.end);
        int frames=map.frame(opts.end)-map.frame(opts.first);
        const qint64 bytes=qint64(int(opts.encoding)+2)*opts.channels*frames;
        const int fileCount=stems?count:1;
        summary->setText(QString("%1 s     ·     %2     ·     %3 MiB")
            .arg(frames/double(opts.rate),0,'f',3).arg(fileCount==1?"1 file":QString("%1 files").arg(fileCount))
            .arg(double(bytes)*fileCount/(1024*1024),0,'f',2));
        if(!midi() && opts.needsRf64(frames))summary->setText(summary->text()+"   ·   RF64");
        path->setPlaceholderText(QDir::toNativeSeparators(QDir(dir).filePath(defaultName())));
        go->setText(stems?"Export stems":"Export");
        hint->setText(stems?"One aligned WAV per track in a new folder. Includes track automation and effects, not the master.":
            opts.source==Bus::Mix?"Includes all audible tracks, automation and master level.":
            "One track after gain, mute and balance, before the master fader.");
        if(midi()){
            hint->setText("Notes, velocity, tempo and meter. No audio, mix, instruments or slides. Muted notes are included.");
            summary->setText(QString("%1 s     ·     960 PPQ     ·     %2")
                .arg(frames/double(opts.rate),0,'f',3).arg(opts.source==Bus::Mix && count!=1?QString("%1 note tracks").arg(count):"1 note track"));
            go->setText("Export MIDI");
        }
        errorLine->hide();
    };
    connect(source,&QComboBox::currentIndexChanged,&d,[&]{
        if(!path->text().isEmpty())path->setText(QDir(QFileInfo(path->text()).absolutePath()).filePath(defaultName()));
        update();
    });
    connect(format,&QComboBox::currentIndexChanged,&d,[&]{
        bool previouslyMidi=source->findData(int(Bus::Stems))<0;
        if(previouslyMidi!=midi()){
            auto oldBus=source->currentData();
            QSignalBlocker block(source);source->clear();
            populateSources(midi());
            source->setCurrentIndex(std::max(0,source->findData(oldBus)));
            if(!path->text().isEmpty()){
                QFileInfo previous(path->text());
                auto name=oldBus.toInt()==int(Bus::Stems)?defaultName():previous.completeBaseName()+extension();
                path->setText(previous.dir().filePath(name));
            }
        }
        update();d.adjustSize();
    });
    for(auto c:{rate,channels,range})connect(c,&QComboBox::currentIndexChanged,&d,update);
    connect(from,&QSpinBox::valueChanged,&d,[&](int n){to->setMinimum(n);update();});
    connect(to,&QSpinBox::valueChanged,&d,update);
    update();
    auto complain=[&](QString text){errorLine->setText(text);errorLine->show();};
    QFutureWatcher<QString> watcher;QTimer poll;
    connect(&poll,&QTimer::timeout,&d,[&]{progress->setValue(d.progress.permille.load());});
    QString target;
    connect(&watcher,&QFutureWatcher<QString>::finished,&d,[&]{
        poll.stop();d.running=false;
        auto message=watcher.result();
        if(message.isEmpty()){d.accept();return;}
        panel->setEnabled(true);go->setEnabled(true);progress->hide();
        complain(message);
    });
    connect(buttons,&QDialogButtonBox::accepted,&d,[&]{
        if(d.running)return;
        auto opts=specs();target=destination();QFileInfo info(target);
        if(!info.isAbsolute()||!info.dir().exists()||info.fileName().isEmpty()){
            complain("Choose a path inside an existing folder.");return;
        }
        if(info.exists()||info.isSymLink()){
            if(opts.source==Bus::Stems){complain("Choose a new folder. Existing folders are never merged.");return;}
            if(info.isSymLink()||!info.isFile()){complain("Choose a regular file.");return;}
            if(QMessageBox::question(&d,"Replace file?",QString("Replace %1?").arg(info.fileName()),
                                      QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes)return;
        }
        errorLine->hide();d.running=true;
        panel->setEnabled(false);go->setEnabled(false);
        progress->setValue(0);progress->show();d.progress.cancel.store(false);poll.start(40);
        watcher.setFuture(QtConcurrent::run([copy=song,out=pathOf(target),opts,external=vstSnapshot(),wet=vstWetSnapshot(),printer=ay->printer(),effects=ay->effects(song,true),monitor=&d.progress]()->QString{
            try{auto stems=printer.run(copy,opts,monitor);exportSong(copy,out,opts,monitor,external,wet,stems,effects);return {};}
            catch(const std::exception& e){return QString::fromUtf8(e.what());}
            catch(...){return "Export failed.";}
        }));
    });
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    d.setMinimumWidth(435);
    if(d.exec()==QDialog::Accepted)status->setText("Exported "+QFileInfo(target).fileName());
    // Keep progress state alive even if the application is being torn down.
    if(d.running){d.progress.cancel.store(true);watcher.waitForFinished();}
}
}
