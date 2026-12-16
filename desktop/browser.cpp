// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "browser.hpp"
#include "project_browser.hpp"
#include "channels.hpp"
#include "catalog_view.hpp"
#include <QStackedWidget>
#include <QTabBar>
#include "window.hpp"
#include <QApplication>
#include <QFileDialog>
#include <QEvent>
#include <QDrag>
#include <QMimeData>
#include <QSettings>
#include <QScroller>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <cmath>

namespace ui {
namespace {
constexpr int rowHeight=31;
struct DecodeResult {SamplePtr sample;QString error;};
class Wave final : public QWidget {
    Browser& b;
    SamplePtr shown;
    int lastWidth=0;
    std::vector<float> peaks;
public:
    explicit Wave(Browser& panel):b(panel){setFixedHeight(64);}
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.fillRect(rect(),floorInk);
        if(!b.sample){shown.reset();return;}
        const auto& s=*b.sample;
        if(shown!=b.sample || lastWidth!=width()){
            shown=b.sample;lastWidth=width();
            peaks.assign(width(),0.f);
            for(int i=0;i<s.frames();++i){
                int col=int(int64_t(i)*width()/s.frames());
                for(int c=0;c<s.channels;c++)
                    peaks[col]=std::max(peaks[col],std::abs(s.pcm[i*s.channels+c]/32768.f));
            }
        }
        int played=int(int64_t(b.w.sound.previewPosition())*s.rate*width()/(int64_t(s.frames())*Rate));
        int mid=height()/2;
        for(int x=0;x<width();++x){
            int h=int(peaks[x]*(mid-2));
            line(p,x,mid-h,x,mid+h,x<played?amber:dim);
        }
        if(b.previewing())line(p,played,0,played,height(),amber);
    }
};
class FileFilter final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    bool filterAcceptsRow(int row,const QModelIndex& parent) const override {
        auto source=static_cast<QFileSystemModel*>(sourceModel());
        auto index=source->index(row,0,parent);
        // Keep directories reachable without recursively traversing the disk.
        if(source->isDir(index))return true;
        QString name=source->fileName(index);
        return (name.endsWith(".wav",Qt::CaseInsensitive)||name.endsWith(".ayaori",Qt::CaseInsensitive))
            && QSortFilterProxyModel::filterAcceptsRow(row,parent);
    }
};
class Locations final : public Selector {
    Browser& panel;
public:
    explicit Locations(Browser& browser):panel(browser){}
    bool event(QEvent* e) override {
        // Count only on demand. A large sample directory can arrive in
        // hundreds of batches and should not be recounted after each one.
        if(e->type()==QEvent::ToolTip)panel.updateCount();
        return Selector::event(e);
    }
};
class FileView final : public QTreeView {
    Browser& b;
public:
    explicit FileView(Browser& browser):b(browser){
        setDragEnabled(true);setDragDropMode(DragOnly);
    }
    void startDrag(Qt::DropActions) override {
        if(!b.sample || !currentIndex().isValid() || b.fileAt(currentIndex())!=b.selection)return;
        QDrag drag(this);
        auto data=new QMimeData;
        data->setData("application/x-ayaori-sample",QByteArray::number(b.sequence));
        drag.setMimeData(data);drag.exec(Qt::CopyAction);
    }
};
class FileRow final : public QStyledItemDelegate {
    Browser& panel;
public:
    explicit FileRow(Browser& b):QStyledItemDelegate(&b),panel(b){}
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override{return {90,panel.w.prefs.touch?44:rowHeight};}
    void paint(QPainter* painter,const QStyleOptionViewItem& o,const QModelIndex& index) const override {
        auto& p=*painter;p.save();p.setClipRect(o.rect);
        auto r=o.rect;bool selected=o.state&QStyle::State_Selected;
        bool folder=panel.fs->isDir(panel.filtered->mapToSource(index));
        auto name=index.data().toString();bool song=name.endsWith(".ayaori",Qt::CaseInsensitive);
        if(selected){p.fillRect(r,floorInk);p.fillRect(r,QColor(amber.red(),amber.green(),amber.blue(),35));p.fillRect(r.left(),r.y(),2,r.height(),amber);}
        else if(o.state&QStyle::State_MouseOver)p.fillRect(r,slab);
        auto c=selected?amber:folder?dim:song?violet:low;
        int x=r.x()+11,y=r.center().y()+1;
        if(folder||song)glyph(p,folder?G::Folder:G::Arrange,QRectF(x,y-8,16,16),c);
        else{
            int h[]={2,5,3,7,4,2};
            for(int i=0;i<6;++i)line(p,x+2+i*2,y-h[i],x+2+i*2,y+h[i],c);
        }
        auto f=type(12,folder);
        auto rect=r.adjusted(35,0,folder?-23:-7,0);
        text(p,rect,QFontMetrics(f).elidedText(name,Qt::ElideMiddle,rect.width()),selected?amber:folder?ink:dim,12,folder);
        if(folder)glyph(p,G::Forward,QRectF(r.right()-20,y-6,12,12),low);
        p.restore();
    }
};
}
void Browser::applyDensity(){
    bool touch=w.prefs.touch;
    catalog->applyDensity();
    project->applyDensity();
    auto* tabs=findChild<QTabBar*>("browserPages");
    tabs->setFixedHeight(touch?44:32);
    tabs->setStyleSheet(QString("QTabBar#browserPages::tab {padding: 0px 2px; min-height: %1px;}").arg(tabs->height()-2));
    setMinimumWidth(touch?222:192);
    back->parentWidget()->setFixedHeight(touch?44:32);
    favorite->parentWidget()->setFixedHeight(touch?52:40);
    search->parentWidget()->setFixedHeight(touch?52:40);
    autoListen->parentWidget()->setFixedHeight(touch?44:32);
    listen->parentWidget()->setFixedHeight(touch?44:34);
    search->setMinimumHeight(touch?44:0);
    locations->setMinimumHeight(touch?44:0);
    if(touch)QScroller::grabGesture(view->viewport(),QScroller::TouchGesture);
    else QScroller::ungrabGesture(view->viewport());
    // Drop the view's cached uniform height when restoring desktop density.
    view->setUniformRowHeights(false);
    view->doItemsLayout();
    view->setUniformRowHeights(true);
    view->doItemsLayout();
}
Browser::Browser(Window& owner,const QString& path):w(owner) {
    setObjectName("browser");setAccessibleName("Files, plug-ins, samples and project resources");setMinimumWidth(192);setMaximumWidth(440);
    auto outer=column(this);
    auto tabs=new QTabBar;
    tabs->setObjectName("browserPages");tabs->setAccessibleName("Browse library");
    tabs->setDrawBase(false);tabs->setFixedHeight(32);tabs->setExpanding(true);
    tabs->addTab("Files");tabs->addTab("Plug-ins");tabs->addTab("Samples");tabs->addTab("Project");
    tabs->setFont(type(11,true));
    outer->addWidget(tabs);
    auto stack=new QStackedWidget;outer->addWidget(stack,1);
    auto files=new QWidget;stack->addWidget(files);
    catalog=new CatalogView(w,CatalogUse::Sidebar);stack->addWidget(catalog);
    project=new ProjectBrowser(w);stack->addWidget(project);
    catalog->choose=[this](Entry e,int target){w.install(e,target);};
    connect(tabs,&QTabBar::currentChanged,this,[this,stack](int index){
        stack->setCurrentIndex(index==3?2:index?1:0);
        if(index==3){w.sound.stopPreview();project->sync();project->list->setFocus();return;}
        if(index){w.sound.stopPreview();catalog->showSamples(index==2);catalog->focusSearch();catalog->sync();}
        else search->setFocus();
    });
    box=column(files);
    auto top=row(bar(box,32),0);
    top->addSpacing(12);label(top,"Folder",ink,13,true);top->addStretch();
    back=button(top,G::Back,"Previous folder",[this]{
        while(!recent.isEmpty()){
            auto dest=recent.takeLast();
            if(QFileInfo(dest).isDir()){browse(dest,false);return;}
        }
        back->setEnabled(false);
    },28);
    up=button(top,G::Up,"Parent folder",[this]{
        QDir dir(current);if(dir.cdUp())browse(dir.absolutePath());
    },28);
    button(top,G::Folder,"Choose a folder…",[this]{
        auto dir=QFileDialog::getExistingDirectory(this,"Browse samples and projects",current);
        if(!dir.isEmpty())browse(dir);
    },32);
    auto f=row(bar(box,40),4);
    search=new QLineEdit;search->setObjectName("fileSearch");search->setAccessibleName("Search this folder");
    search->setPlaceholderText("Search this folder");search->setClearButtonEnabled(true);
    f->addWidget(search);
    auto places=row(bar(box,40),4);
    locations=new Locations(*this);locations->setAccessibleName("Location and favorites");locations->setObjectName("places");
    locations->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);places->addWidget(locations,1);
    favorite=button(places,G::Star,"Pin or unpin this folder",[this]{setFavorite();},30);
    favorite->setCheckable(true);
    connect(locations,&QComboBox::activated,this,[this](int i){browse(locations->itemData(i).toString());});
    fs=new QFileSystemModel(this);fs->setOption(QFileSystemModel::DontUseCustomDirectoryIcons);
    fs->setReadOnly(true);fs->setFilter(QDir::AllEntries|QDir::AllDirs|QDir::NoDotAndDotDot);
    fs->sort(0,Qt::AscendingOrder);
    filtered=new FileFilter(this);filtered->setSourceModel(fs);
    filtered->setFilterCaseSensitivity(Qt::CaseInsensitive);filtered->setFilterKeyColumn(0);
    view=new FileView(*this);view->setObjectName("files");view->setAccessibleName("WAV samples and projects");
    view->setModel(filtered);view->setItemDelegate(new FileRow(*this));view->setMouseTracking(true);
    view->setHeaderHidden(true);view->setRootIsDecorated(false);view->setItemsExpandable(false);
    view->setExpandsOnDoubleClick(false);view->setUniformRowHeights(true);
    view->setEditTriggers(QAbstractItemView::NoEditTriggers);view->setFrameShape(QFrame::NoFrame);
    view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    for(int col=1;col<4;++col)view->setColumnHidden(col,true);
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    box->addWidget(view,1);
    audition=new QWidget;
    auto preview=column(audition,10,5);
    auto title=row(bar(preview,32));
    sampleName=label(title,"",ink,12,true);sampleName->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    title->setStretch(0,1);
    autoListen=button(title,G::Phones,"Preview automatically on selection",[this]{
        if(!autoListen->isChecked())w.sound.stopPreview();else if(sample)play();
    },30);
    autoListen->setCheckable(true);autoListen->setChecked(false);
    wave=new Wave(*this);preview->addWidget(wave);
    auto bottom=row(bar(preview,34));
    listen=button(bottom,G::Play,"Preview / stop",[this]{play();},30);
    listen->setObjectName("preview");
    info=label(bottom,"",dim,11,false,true);info->setWordWrap(true);bottom->addStretch();
    assign=button(bottom,G::Add,"Add sample on a new track • Double-click WAV",[this]{addSample();},28);
    assign->setObjectName("assignSample");
    audition->hide();box->addWidget(audition);
    connect(view->selectionModel(),&QItemSelectionModel::currentChanged,this,
            [this](const QModelIndex& idx){choose(idx);});
    auto refresh=new QTimer(this);refresh->setInterval(40);
    connect(refresh,&QTimer::timeout,this,[this]{
        if(audition->isVisible() && (previewing()||listen->symbol==G::Stop))syncPreview();
    });
    refresh->start();
    connect(search,&QLineEdit::textChanged,this,[this](const QString& q){
        filtered->setFilterFixedString(q.trimmed());
    });
    connect(view,&QTreeView::activated,this,[this](const QModelIndex& idx){activate(idx);});
    if(!w.settingsPath.isEmpty()){
        QSettings local(w.settingsPath+".browser",QSettings::IniFormat);
        stars=local.value("places").toStringList().mid(0,24);
    }
    browse(path);
}
void Browser::updateCount(){
    int samples=0,projects=0;
    for(int i=0;i<filtered->rowCount(view->rootIndex());++i){
        auto index=filtered->index(i,0,view->rootIndex());
        if(fs->isDir(filtered->mapToSource(index)))continue;
        if(index.data().toString().endsWith(".wav",Qt::CaseInsensitive))++samples;else ++projects;
    }
    const auto summary=samples+projects?QString("WAV: %1   ·   Projects: %2").arg(samples).arg(projects):
        search->text().isEmpty()?QString("No WAV or project files here"):QString("No matching files here");
    locations->setToolTip(QDir::toNativeSeparators(current).toHtmlEscaped()+"\n"+summary);
}
void Browser::setFavorite(){
    if(stars.contains(current))stars.removeAll(current);
    else{stars.prepend(current);if(stars.size()>24)stars.removeLast();}
    if(!w.settingsPath.isEmpty()){
        QSettings local(w.settingsPath+".browser",QSettings::IniFormat);local.setValue("places",stars);
    }
    refreshLocations();
}
void Browser::refreshLocations(){
    locations->clear();
    auto add=[&](QString dir){
        QString name=QFileInfo(dir).fileName();
        locations->addItem(name.isEmpty()?QDir::toNativeSeparators(dir):name,dir);
        locations->setItemData(locations->count()-1,QDir::toNativeSeparators(dir).toHtmlEscaped(),Qt::ToolTipRole);
    };
    add(current);
    for(auto& dir:stars)if(dir!=current)add(dir);
    for(const auto& dir:w.prefs.folders.paths(Source::Samples))if(locations->findData(dir)<0)add(dir);
    if(!w.testing)for(auto type:{QStandardPaths::MusicLocation,QStandardPaths::DocumentsLocation,QStandardPaths::HomeLocation}){
        auto dir=QStandardPaths::writableLocation(type);
        if(QFileInfo(dir).isDir()&&locations->findData(dir)<0)add(dir);
    }
    locations->setToolTip(QDir::toNativeSeparators(current).toHtmlEscaped());
    favorite->setChecked(stars.contains(current));
    back->setEnabled(!recent.isEmpty());up->setEnabled(!QDir(current).isRoot());
}
void Browser::browse(QString path,bool remember) {
    QFileInfo info(path);
    if(!info.isDir()||!info.isReadable()){
        refreshLocations();
        if(w.status)w.status->setText("Folder is unavailable: "+path);
        return;
    }
    if(remember&&!current.isEmpty()&&current!=info.absoluteFilePath()){
        recent.append(current);if(recent.size()>64)recent.removeFirst();
    }
    choose({});search->clear();view->clearSelection();current=info.absoluteFilePath();
    auto idx=fs->setRootPath(current);
    view->setRootIndex(filtered->mapFromSource(idx));
    refreshLocations();
}
QString Browser::fileAt(const QModelIndex& idx)const{return fs->filePath(filtered->mapToSource(idx));}
bool Browser::previewing() const{
    return w.sound.previewing() && w.sound.previewGeneration()==previewEpoch;
}
void Browser::hideEvent(QHideEvent*){if(previewing())w.sound.stopPreview();}
void Browser::syncPreview(){
    listen->symbol=previewing()?G::Stop:G::Play;
    listen->update();wave->update();
}
void Browser::play(){
    if(previewing())w.sound.stopPreview();
    else if(!w.sound.previewSample(sample))
        w.status->setText("No compatible 48 kHz stereo output for preview.");
    else previewEpoch=w.sound.previewGeneration();
    syncPreview();
}
void Browser::choose(const QModelIndex& idx){
    auto path=idx.isValid()?fileAt(idx):QString();
    if(selection==path)return;
    if(previewing())w.sound.stopPreview();
    auto request=++sequence;
    selection=path;sample.reset();
    if(!path.endsWith(".wav",Qt::CaseInsensitive)||QFileInfo(path).isDir()){
        audition->hide();return;
    }
    audition->show();listen->setEnabled(false);assign->setEnabled(false);wave->hide();
    auto name=QFileInfo(path).fileName();
    sampleName->setTextFormat(Qt::PlainText);
    sampleName->setText(QFontMetrics(sampleName->font()).elidedText(name,Qt::ElideMiddle,width()-56));
    sampleName->setToolTip(name.toHtmlEscaped());info->setText("Reading WAV…");
    auto result=new QFutureWatcher<DecodeResult>(this);
    const auto epoch=w.sound.previewGeneration();
    connect(result,&QFutureWatcher<DecodeResult>::finished,this,[this,result,request,epoch]{
        result->deleteLater();
        if(request!=sequence)return;
        auto decoded=result->result();
        if(!decoded.sample){info->setText("Cannot preview");w.status->setText(decoded.error);return;}
        sample=std::move(decoded.sample);wave->show();listen->setEnabled(true);assign->setEnabled(true);
        info->setText(QString("%1 s   %2 kHz").arg(double(sample->frames())/sample->rate,0,'f',2)
                      .arg(sample->rate/1000.,0,'g',4));
        syncPreview();
        // An older decode cannot steal the output from a later clip audition.
        if(view->isVisible() && autoListen->isChecked() && !QApplication::activeModalWidget() &&
           w.sound.previewGeneration()==epoch)play();
    });
    result->setFuture(QtConcurrent::run([path]{
        try{return DecodeResult{readSourceWav(pathOf(path)),{}};}
        catch(const std::exception& e){return DecodeResult{nullptr,QString::fromUtf8(e.what())};}
    }));
}
void Browser::attach(int track){
    if(!sample || track<0 || track>=devices::Master)return;
    // The Studio sampler uses the same per-note position curve as Kinu
    // and SF2. Let History validate the edit instead of rejecting slides.
    ++w.libraryTicket[track];
    w.sound.stopPreview();
    const int root=sampleRoot(w.song.tracks[track],track);
    const auto before=w.song;
    w.song.tracks[track].sample={sample,root};
    w.song.tracks[track].external={};w.song.tracks[track].ay={};
    auto& prior=w.song.rack.instruments[track];
    if(prior.midiPort)prior={};
    prior.enabled=false;
    w.activateTrack(track,QFileInfo(selection).completeBaseName());
    if(w.song!=before&&!w.commit(before))return;
    w.select(track,w.slot);
}
void Browser::addSample(){
    const int target=w.freeTrack();
    if(target<0)w.status->setText("All 16 tracks are in use. Drop the sample onto a track to replace its source.");
    else attach(target);
}
void Browser::activate(QModelIndex idx){
    if(!idx.isValid())return;
    auto path=fileAt(idx);
    if(fs->isDir(filtered->mapToSource(idx)))browse(path);
    else if(path.endsWith(".ayaori",Qt::CaseInsensitive))w.openFile(path);
    else if(path==selection && sample)addSample();
}
}
