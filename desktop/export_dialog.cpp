// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
#include "ay_host.hpp"
#include "export.hpp"
#include "export_formats.hpp"
#include "sheet_controls.hpp"
#include "wave_header.hpp"
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScreen>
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
    auto box=column(&d,14,9);
    auto header=new QHBoxLayout;box->addLayout(header);
    label(header,"Export",ink,18,true);header->addStretch();
    auto mode=new Selector;mode->setObjectName("exportType");mode->setAccessibleName("Export type");
    mode->addItems({"Audio","MIDI · Type 1"});mode->setMinimumWidth(152);header->addWidget(mode);
    auto midi=[&]{return mode->currentIndex()==1;};
    auto scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);box->addWidget(scroll,1);
    auto panel=new QWidget;scroll->setWidget(panel);
    auto inner=column(panel,3,7);
    auto form=new QFormLayout;form->setHorizontalSpacing(14);form->setVerticalSpacing(6);inner->addLayout(form);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto combo=[&](QString id,QString title){
        auto c=new Selector;c->setObjectName(id);c->setAccessibleName(title);
        c->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);c->setMinimumWidth(88);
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
    auto from=new SheetNumber;auto to=new SheetNumber;
    from->setObjectName("firstBar");to->setObjectName("lastBar");
    const int lastBar=song.meter.position(song.endTick()-1).bar;
    const int maxBar=song.meter.position(MaxSongTicks-1).bar;
    from->setRange(1,maxBar);to->setRange(1,maxBar);to->setValue(lastBar);
    from->setAccessibleName("First bar");to->setAccessibleName("Last bar, inclusive");
    barLine->addWidget(from,1);label(barLine,"through",dim);barLine->addWidget(to,1);
    form->addRow("Bars",bars);form->setRowVisible(bars,false);
    auto hint=label(inner,{},dim,12);hint->setWordWrap(true);
    auto formats=new ExportFormats(song.info.hasTags());inner->addWidget(formats);
    auto format=formats->wav;
    const auto tagBytes=song.info.hasTags()?bounce::Tags(&song.info).riff().size():0;
    label(inner,"DESTINATION",dim,11,true,true)->setFixedHeight(17);
    auto fileRow=new QHBoxLayout;fileRow->setSpacing(6);inner->addLayout(fileRow);
    auto path=new QLineEdit;path->setObjectName("destination");path->setAccessibleName("Export destination");
    path->setClearButtonEnabled(true);fileRow->addWidget(path,1);
    auto dir=file.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::MusicLocation):QFileInfo(file).absolutePath();
    if(!QDir(dir).exists())dir=QDir::homePath();
    const QString name=file.isEmpty()?"Untitled":QFileInfo(file).completeBaseName();
    auto specs=[&]{
        ExportSpec options;options.end=song.endTick();
        options.encoding=midi()?Encoding::Midi1:Encoding(format->currentIndex());options.source=Bus(source->currentData().toInt());
        options.rate=rate->currentData().toInt();options.channels=channels->currentData().toInt();
        if(range->currentData().toInt()==1){options.first=tr.visibleStart(slot);options.end=tr.end(slot);}
        if(range->currentData().toInt()==2){
            options.first=song.meter.tick({from->value(),1,0});
            options.end=to->value()==maxBar?MaxSongTicks:song.meter.tick({to->value()+1,1,0});
        }
        if(range->currentData().toInt()==3){options.first=song.cycle.first;options.end=song.cycle.end;}
        return options;
    };
    auto extension=[&]()->QString{
        if(midi())return ".mid";
        auto f=formats->selection();
        for(int i=0;i<bounce::FormatCount;++i)if(f.enabled[i])return bounce::extensions[i];
        return {};
    };
    auto defaultName=[&]{
        auto opts=specs();
        if(opts.source==Bus::Stems)return name+" - Stems";
        return (int(opts.source)<0?name:name+" - "+QString::fromStdString(stemLabel(song,int(opts.source))))+extension();
    };
    auto destination=[&]{
        auto current=path->text().trimmed();
        if(current.isEmpty())current=defaultName();
        if(QDir::isRelativePath(current))current=QDir(dir).absoluteFilePath(current);
        return QDir::cleanPath(QDir::fromNativeSeparators(current));
    };
    auto* choose=button(fileRow,G::Folder,"Choose destination",[&]{
        QString choice;
        if(specs().source==Bus::Stems){
            auto home=QFileDialog::getExistingDirectory(&d,"Parent folder for the new stems folder",dir);
            if(!home.isEmpty())choice=QDir(home).filePath(defaultName());
        }else{
            auto filter=midi()?QString("MIDI sequence (*.mid)"):QString("Audio (*%1)").arg(extension());
            choice=QFileDialog::getSaveFileName(&d,midi()?"Export MIDI":"Choose audio name",
                bounce::outputPath(destination(),extension()),filter,nullptr,QFileDialog::DontConfirmOverwrite);
        }
        if(!choice.isEmpty())path->setText(QDir::toNativeSeparators(choice));
    },36,true);
    choose->setObjectName("browseExport");choose->setFocusPolicy(Qt::StrongFocus);
    auto* folderName=new QLineEdit;inner->addWidget(folderName);
    folderName->setObjectName("outputFolder");folderName->setAccessibleName("Output folder");
    folderName->setReadOnly(true);folderName->setFont(type(12));folderName->setFixedHeight(21);
    folderName->setStyleSheet(QStringLiteral("QLineEdit{padding:0;background:transparent;color:%1;border:1px solid transparent;}"
                                              "QLineEdit:focus{border-color:%2;}").arg(dim.name(),amber.name()));
    auto preview=new QPlainTextEdit;preview->setObjectName("outputFiles");
    preview->setAccessibleName("Output files and collisions");preview->setReadOnly(true);
    preview->setTabChangesFocus(true);preview->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    preview->setWordWrapMode(QTextOption::WrapAnywhere);preview->setFont(type(12,false,true));
    preview->setStyleSheet(QStringLiteral("QPlainTextEdit{padding:3px;color:%1;background:%2;border:1px solid %3;border-radius:3px;}"
                                          "QPlainTextEdit:focus{border-color:%4;}")
        .arg(ink.name(),bed.name(),seam.name(),amber.name()));
    inner->addWidget(preview);inner->addStretch();
    auto summary=label(box,{},amber,12,true,true);summary->setWordWrap(true);summary->setObjectName("rangeSummary");
    auto errorLine=label(box,{},red,12);errorLine->setTextFormat(Qt::PlainText);errorLine->setObjectName("exportError");errorLine->hide();errorLine->setWordWrap(true);
    errorLine->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    auto progress=new QProgressBar;progress->setRange(0,1000);progress->hide();box->addWidget(progress);
    auto buttons=new QDialogButtonBox;
    box->addWidget(buttons);
    auto go=sheetKey(buttons,"Export",QDialogButtonBox::AcceptRole);go->setObjectName("render");
    sheetKey(buttons,"Cancel",QDialogButtonBox::RejectRole)->setObjectName("cancelExport");
    go->setMinimumWidth(go->fontMetrics().horizontalAdvance("Export stems")+36);
    path->setToolTip("File names without a folder are saved in "+QDir::toNativeSeparators(dir));
    auto update=[&]{
        auto opts=specs();
        bool stems=opts.source==Bus::Stems;
        for(auto* c:{source,range})c->setToolTip(c->currentData(Qt::ToolTipRole).toString());
        form->setRowVisible(bars,range->currentData().toInt()==2);
        form->setRowVisible(rate,!midi());form->setRowVisible(channels,!midi());
        formats->setVisible(!midi());formats->updateRate(opts.rate);
        const auto f=formats->selection();
        choose->setEnabled(midi() || f.count()>0);
        auto map=timeline(song,opts.rate,opts.end);
        int frames=map.frame(opts.end)-map.frame(opts.first);
        const int fileCount=(stems?count:1)*f.count();
        auto description=QString("%1 s   ·   %2").arg(frames/double(opts.rate),0,'f',3)
            .arg(fileCount==1?"1 file":QString("%1 files").arg(fileCount));
        if(f.enabled[bounce::Wave]){
            const io::WaveHeader wav(opts,frames,f.includeTags?uint64_t(tagBytes):0);
            const auto size=(wav.riffSize+8+(wav.rf64?36:0))*(stems?count:1);
            description+=QString("   ·   %1 %2 MiB").arg(wav.rf64?"RF64":"WAV").arg(double(size)/(1024*1024),0,'f',2);
        }
        summary->setText(description);
        go->setEnabled(midi() || f.count()>0);
        QStringList lines;folderName->hide();
        if(!midi() && !f.count())lines<<"Enable at least one audio format.";
        else try{
            const auto outputs=bounce::prepare(song,destination(),opts,f);
            const auto folder=QDir::toNativeSeparators(QFileInfo(outputs.files.first().file).absolutePath());
            folderName->setText(folder);folderName->setToolTip("<qt>"+folder.toHtmlEscaped()+"</qt>");folderName->show();
            for(const auto& item:outputs.files){
                const auto shown=QFileInfo(item.file).fileName();
                lines<<(item.prior.exists?"Replace?  "+shown:shown);
            }
        }catch(const std::exception& e){lines<<QString::fromUtf8(e.what());}
        preview->setPlainText(lines.join("\n"));preview->setFixedHeight(17+preview->fontMetrics().lineSpacing()*std::clamp(int(lines.size()),2,4));
        path->setPlaceholderText(QDir::toNativeSeparators(QDir(dir).filePath(defaultName())));
        go->setText(stems?"Export stems":"Export");
        hint->setText(stems?"Aligned files in a new folder. Includes track inserts, not the master.":
            opts.source==Bus::Mix?"All audible tracks, automation and master effects.":
            "One track after gain, mute and balance, before the master fader.");
        if(midi()){
            hint->setText("Notes, velocity, tempo and meter. No audio, mix, instruments or slides. Muted notes are included.");
            summary->setText(QString("%1 s     ·     960 PPQ     ·     %2")
                .arg(frames/double(opts.rate),0,'f',3).arg(opts.source==Bus::Mix && count!=1?QString("%1 note tracks").arg(count):"1 note track"));
            go->setText("Export MIDI");
        }
        errorLine->hide();
    };
    connect(source,&QComboBox::currentIndexChanged,&d,update);
    connect(mode,&QComboBox::currentIndexChanged,&d,[&]{
        auto oldBus=source->currentData();
        QSignalBlocker block(source);source->clear();
        populateSources(midi());
        source->setCurrentIndex(std::max(0,source->findData(oldBus)));
        if(oldBus.toInt()==int(Bus::Stems))path->clear();
        update();
    });
    formats->changed=update;
    connect(path,&QLineEdit::textChanged,&d,update);
    for(auto c:{rate,channels,range})connect(c,&QComboBox::currentIndexChanged,&d,update);
    connect(from,&QSpinBox::valueChanged,&d,[&](int n){to->setMinimum(n);update();});
    connect(to,&QSpinBox::valueChanged,&d,update);
    update();
    auto complain=[&](QString text){errorLine->setText(text);errorLine->show();};
    QFutureWatcher<QString> watcher;QTimer poll;
    connect(&poll,&QTimer::timeout,&d,[&]{progress->setValue(d.progress.permille.load());});
    QString target;int fileTotal=0;
    connect(&watcher,&QFutureWatcher<QString>::finished,&d,[&]{
        poll.stop();d.running=false;
        auto message=watcher.result();
        if(message.isEmpty()){d.accept();return;}
        mode->setEnabled(true);panel->setEnabled(true);go->setEnabled(true);progress->hide();
        complain(message);
    });
    connect(buttons,&QDialogButtonBox::accepted,&d,[&]{
        if(d.running)return;
        bounce::Batch batch;
        try{batch=bounce::prepare(song,destination(),specs(),formats->selection());}
        catch(const std::exception& e){complain(QString::fromUtf8(e.what()));return;}
        const auto collisions=batch.collisions();
        if(!collisions.isEmpty()){
            QMessageBox ask(QMessageBox::Question,"Replace files?",{},QMessageBox::Yes|QMessageBox::No,&d);
            ask.setTextFormat(Qt::PlainText);
            ask.setText("Replace these existing files?\n"+QDir::toNativeSeparators(collisions.join("\n")));
            ask.setDefaultButton(QMessageBox::No);
            if(ask.exec()!=QMessageBox::Yes)return;
        }
        target=batch.folder.isEmpty()?batch.files.first().file:batch.folder;fileTotal=int(batch.files.size());
        errorLine->hide();d.running=true;
        mode->setEnabled(false);panel->setEnabled(false);go->setEnabled(false);
        progress->setValue(0);progress->show();d.progress.cancel.store(false);poll.start(40);
        watcher.setFuture(QtConcurrent::run([copy=song,batch=std::move(batch),external=vstSnapshot(),wet=vstWetSnapshot(),printer=ay->printer(),effects=ay->effects(song,true),monitor=&d.progress]()->QString{
            try{
                auto stems=printer.run(copy,batch.spec,monitor);
                bounce::render(batch,copy,monitor,external,wet,stems,effects);return {};
            }
            catch(const std::exception& e){return QString::fromUtf8(e.what());}
            catch(...){return "Export failed.";}
        }));
    });
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    d.resize(QSize(532,664).boundedTo(screen()->availableSize()-QSize(30,60)));
    if(d.exec()==QDialog::Accepted)status->setText(fileTotal>1?QString("Exported %1 files to %2").arg(fileTotal)
        .arg(QFileInfo(target).isDir()?target:QFileInfo(target).absolutePath()):"Exported "+QFileInfo(target).fileName());
    // Keep progress state alive even if the application is being torn down.
    if(d.running){d.progress.cancel.store(true);watcher.waitForFinished();}
}
}
