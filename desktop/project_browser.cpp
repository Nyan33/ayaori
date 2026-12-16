// SPDX-License-Identifier: GPL-3.0-only
#include "project_browser.hpp"
#include "audio_clip_view.hpp"
#include "control_lane.hpp"
#include "window.hpp"
#include <QDialog>
#include <QDrag>
#include <QDropEvent>
#include <QFileInfo>
#include <QHideEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QScroller>
#include <QStyledItemDelegate>

namespace ui {
namespace {
constexpr auto mime="application/x-ayaori-project";
class AssetList final : public QListWidget {
    ProjectBrowser& page;
    QPersistentModelIndex anchor;
    bool rangePress=false;
public:
    explicit AssetList(ProjectBrowser& owner):page(owner){}
    void startDrag(Qt::DropActions) override {page.startDrag();}
    void mousePressEvent(QMouseEvent* e) override {
        const auto next=indexAt(e->pos());
        rangePress=false;
        if(e->button()==Qt::LeftButton && next.isValid()){
            // Keep the anchor independent of the current/last Ctrl selection.
            const auto mods=e->modifiers();
            if(mods.testFlag(Qt::ShiftModifier) && currentIndex().isValid()){
                if(!anchor.isValid())anchor=currentIndex();
                const auto first=std::min(anchor.row(),next.row()),last=std::max(anchor.row(),next.row());
                const auto op=mods.testFlag(Qt::ControlModifier)?QItemSelectionModel::Select:QItemSelectionModel::ClearAndSelect;
                selectionModel()->select(QItemSelection(model()->index(first,0),model()->index(last,0)),op);
                selectionModel()->setCurrentIndex(next,QItemSelectionModel::NoUpdate);
                rangePress=true;
                e->accept();return;
            }
            anchor=next;
        }
        QListWidget::mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if(rangePress && e->button()==Qt::LeftButton){rangePress=false;e->accept();return;}
        QListWidget::mouseReleaseEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {
        QListWidget::keyPressEvent(e);
        if(!e->modifiers().testFlag(Qt::ShiftModifier))anchor=currentIndex();
    }
};
class AssetRow final : public QStyledItemDelegate {
    ProjectBrowser& page;
public:
    explicit AssetRow(ProjectBrowser& owner):QStyledItemDelegate(&owner),page(owner){}
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override {
        return {100,page.w.prefs.touch?46:34};
    }
    void paint(QPainter* painter,const QStyleOptionViewItem& o,const QModelIndex& idx) const override {
        if(idx.row()<0 || idx.row()>=int(page.items.size()))return;
        const auto& item=page.items[idx.row()];
        const QRect r=o.rect;
        const bool selected=o.state&QStyle::State_Selected;
        auto& p=*painter;p.save();p.setClipRect(r);
        if(selected){
            p.fillRect(r,floorInk);
            auto wash=amber;wash.setAlpha(30);
            p.fillRect(r,wash);p.fillRect(r.x(),r.y(),3,r.height(),amber);
        }else if(o.state&QStyle::State_MouseOver)p.fillRect(r,slab);
        const auto warning=deck.lightness()>127?QColor("#b1212c"):red;
        const auto tint=item.missing()?warning:selected?amber:item.uses?ink:dim;
        const G icons[]={G::Sound,G::Piano,G::Automation};
        glyph(p,icons[item.kind],QRectF(r.x()+10,r.center().y()-7,16,16),tint);
        const QString usage=item.missing()?"Missing":item.uses?QString("×%1").arg(item.uses):"Unused";
        const int space=QFontMetrics(type(11,true)).horizontalAdvance(usage)+14;
        text(p,r.adjusted(r.width()-space,0,-8,0),usage,item.missing()?warning:dim,11,true,
            Qt::AlignVCenter|Qt::AlignRight);
        const auto title=r.adjusted(33,0,-space-4,0);
        text(p,title,QFontMetrics(type(12)).elidedText(item.label,Qt::ElideMiddle,title.width()),tint);
        p.restore();
    }
};
QString curveTitle(const Song& song,const Automation& curve){
    auto t=curve.target;
    if(bound(t)){
        if(song.clipById(curve.id))return boundCaption(song,t);
        QStringList parts;
        if(t.key.orphan)parts<<"Missing";
        if(!curve.info.source.empty())parts<<QString::fromStdString(curve.info.source);
        parts<<QString::fromStdString(curve.info.name);
        return parts.join(" · ");
    }
    QString text=t.owner?channelName(song,t.owner-1)+" · ":QString();
    if(const auto* d=describe(t))text+=QString::fromWCharArray(d->name);
    return text;
}
QString trackSlot(Window& w,assets::Position pos){
    return w.trackTitle(pos.track)+(pos.slot?" B":" A");
}
}
ProjectBrowser::ProjectBrowser(Window& owner):w(owner){
    setObjectName("projectBrowser");
    auto outer=column(this);
    header=bar(outer,32);
    auto top=row(header);
    kinds=new QTabBar;
    kinds->setObjectName("projectKinds");kinds->setAccessibleName("Project resources");
    kinds->setExpanding(true);kinds->setDrawBase(false);
    kinds->setFont(type(11,true));
    kinds->addTab("Audio");kinds->addTab("Patterns");kinds->addTab("Automation");
    kinds->setTabToolTip(Automation,"Automation clips");
    top->addWidget(kinds,1);
    more=button(top,G::More,"Project item actions",[this]{menu(more->mapToGlobal(QPoint(0,more->height())));},32);
    more->setObjectName("projectItemActions");
    list=new AssetList(*this);
    list->setObjectName("projectItems");
    list->setItemDelegate(new AssetRow(*this));list->setUniformItemSizes(true);
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setDragDropMode(QAbstractItemView::DragOnly);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    list->setMouseTracking(true);
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    list->installEventFilter(this);
    outer->addWidget(list,1);
    empty=new QLabel(list->viewport());
    empty->setAlignment(Qt::AlignCenter);empty->setWordWrap(true);
    empty->setAttribute(Qt::WA_TransparentForMouseEvents);
    empty->setFont(type(12));
    list->viewport()->installEventFilter(this);
    connect(kinds,&QTabBar::currentChanged,this,[this]{
        if(!items.empty() && items.front().kind==Audio)w.sound.stopPreview();
        sync();list->setFocus();
    });
    connect(list,&QListWidget::itemDoubleClicked,this,[this](QListWidgetItem* item){activate(list->row(item));});
    connect(list,&QListWidget::customContextMenuRequested,this,[this](QPoint p){
        auto* clicked=list->itemAt(p);
        if(clicked && !clicked->isSelected())list->setCurrentItem(clicked,QItemSelectionModel::ClearAndSelect);
        if(!clicked && list->selectedItems().isEmpty() && items.empty())return;
        menu(list->viewport()->mapToGlobal(p));
    });
    applyDensity();
}
void ProjectBrowser::applyDensity(){
    const int height=w.prefs.touch?44:32;
    header->setFixedHeight(height);kinds->setFixedHeight(height);
    kinds->setStyleSheet(QString("QTabBar#projectKinds::tab {padding: 0px 2px; min-height: %1px;}").arg(height-2));
    more->setFixedSize(height,height);
    if(w.prefs.touch)QScroller::grabGesture(list->viewport(),QScroller::TouchGesture);
    else QScroller::ungrabGesture(list->viewport());
    list->setUniformItemSizes(false);list->doItemsLayout();
    list->setUniformItemSizes(true);list->doItemsLayout();
}
void ProjectBrowser::resizeEvent(QResizeEvent* e){
    QWidget::resizeEvent(e);
    kinds->setTabText(Automation,width()-more->width()<185?"Auto.":"Automation");
}
void ProjectBrowser::showEvent(QShowEvent* e){QWidget::showEvent(e);sync();}
void ProjectBrowser::hideEvent(QHideEvent* e){
    if(kinds->currentIndex()==Audio)w.sound.stopPreview();
    dragRow=-1;
    QWidget::hideEvent(e);
}
void ProjectBrowser::reset(){
    ++revision;dragRow=-1;
    if(auto* dlg=w.findChild<QDialog*>("missingAssets"))dlg->close();
    list->clear();items.clear();
}
std::vector<ProjectBrowser::Item> ProjectBrowser::rows() const {
    std::vector<Item> result;
    if(kinds->currentIndex()==Audio){
        for(const auto& r:assets::recordings(w.song)){
            const auto& s=r.source->source;
            auto label=QString::fromStdString(s.label);
            if(label.isEmpty())label=QFileInfo(QString::fromStdString(s.path)).fileName();
            if(label.isEmpty())label=QString::fromStdString(r.label);
            if(label.isEmpty())label="Recording";
            const QString hint=label+QString("\n%1 clip(s), %2 instrument reference(s)").arg(r.clips).arg(r.samplers)
                +(s.missing?"\nDouble-click to locate the file.":"\nDouble-click to preview or drag onto the arrangement.");
            result.push_back({Audio,0,label,hint,r.clips+r.samplers,r.samplers,r.source,{}});
        }
    }else if(kinds->currentIndex()==Patterns){
        for(const auto& p:assets::patterns(w.song)){
            QStringList owners;
            for(const auto& use:p.uses)owners<<trackSlot(w,use);
            const auto title=QString("Pattern %1").arg(p.id);
            const auto hint=title+QString(" · %1 notes\n").arg(p.clip->notes.size())+
                (owners.isEmpty()?"Place on an instrument track to open in Piano Roll.":owners.join(", "));
            result.push_back({Patterns,p.id,title,hint,int(p.uses.size()),0,{},p.uses});
        }
    }else{
        auto add=[&](const auto& clip,bool placed){
            const auto label=curveTitle(w.song,clip);
            const auto hint=label+(placed?"\nDouble-click to edit.":"\nDrag onto a track to restore the curve.");
            result.push_back({Automation,clip.id,label,hint,placed?1:0,0,{},{}});
        };
        for(const auto& a:w.song.automation)add(a,true);
        for(const auto& a:w.song.retainedAutomation)add(a,false);
    }
    if(kinds->currentIndex()!=Audio)
        std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.id<b.id;});
    return result;
}
void ProjectBrowser::sync(){
    // Neither preview PCM nor drag handles may outlive their project. A hidden
    // page is populated only on demand; don't scan recordings on every edit.
    if(!isVisible()){
        if(!items.empty()){++revision;dragRow=-1;list->clear();items.clear();}
        return;
    }
    const auto kind=kinds->currentIndex();
    const QString names[]={"Audio","Patterns","Automation"};
    list->setAccessibleName("Project · "+names[kind]);
    const QString hints[]={"Drag a WAV into the arrangement.","Draw notes in Piano Roll.","Create an automation clip."};
    empty->setText(hints[kind]);
    auto next=rows();
    empty->setVisible(next.empty());
    more->setEnabled(!next.empty());
    if(next==items)return;
    ++revision;dragRow=-1;
    std::vector<Item> selected;
    for(auto* row:list->selectedItems())selected.push_back(items.at(list->row(row)));
    const QSignalBlocker block(list);
    const int scroll=list->verticalScrollBar()->value();
    list->clear();items=std::move(next);
    for(const auto& data:items){
        auto* row=new QListWidgetItem(data.label,list);
        row->setToolTip(data.hint.toHtmlEscaped().replace("\n","<br>"));
        row->setData(Qt::AccessibleDescriptionRole,data.hint);
        row->setData(Qt::UserRole,data.id);
        row->setData(Qt::UserRole+1,data.uses);
        if(!data.placeable())row->setFlags(row->flags() & ~Qt::ItemIsDragEnabled);
        if(std::any_of(selected.begin(),selected.end(),[&](const auto& a){return a.sameKey(data);})){
            row->setSelected(true);
            list->setCurrentItem(row,QItemSelectionModel::NoUpdate);
        }
    }
    list->verticalScrollBar()->setValue(scroll);
}
bool ProjectBrowser::eventFilter(QObject* object,QEvent* event){
    if(object==list->viewport() && event->type()==QEvent::Resize)
        empty->setGeometry(list->viewport()->rect().adjusted(12,6,-12,-6));
    if(object==list && (event->type()==QEvent::ShortcutOverride || event->type()==QEvent::KeyPress)){
        auto* key=static_cast<QKeyEvent*>(event);
        const bool del=key->matches(QKeySequence::Delete);
        const bool dup=key->key()==Qt::Key_D && key->modifiers()==Qt::ControlModifier;
        const bool all=key->matches(QKeySequence::SelectAll);
        const bool enter=key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter;
        if(del || dup || all || enter){
            key->accept();
            if(event->type()==QEvent::KeyPress && !key->isAutoRepeat()){
                if(del)remove();
                else if(dup)duplicate();
                else if(all)list->selectAll();
                else activate(list->currentRow());
            }
            return true;
        }
    }
    return QWidget::eventFilter(object,event);
}
void ProjectBrowser::selectUnused(){
    list->clearSelection();
    int count=0;
    for(int i=0;i<list->count();++i)if(!items.at(i).uses){
        if(!count)list->setCurrentRow(i,QItemSelectionModel::NoUpdate);
        list->item(i)->setSelected(true);++count;
    }
    if(!count)w.status->setText("Every item in this category is in use.");
    list->setFocus();
}
void ProjectBrowser::duplicate(){
    const auto selected=list->selectedItems();
    if(selected.size()!=1 || kinds->currentIndex()!=Patterns)return;
    const auto before=std::make_unique<Song>(w.song);
    const int id=assets::duplicatePattern(w.song,items.at(list->row(selected.front())).id);
    if(!id){w.status->setText("Pattern limit reached. Delete an unused pattern first.");return;}
    if(!w.commit(*before))return;
    sync();
    for(int i=0;i<list->count();++i)if(items[i].id==id){
        list->setCurrentRow(i,QItemSelectionModel::ClearAndSelect);list->scrollToItem(list->item(i));break;
    }
    w.status->setText("Independent pattern created. Place it on an instrument to edit.");
}
void ProjectBrowser::remove(){
    std::vector<Item> selected;
    int uses=0;
    for(auto* row:list->selectedItems()){
        const auto& item=items.at(list->row(row));
        if(item.samplers){
            w.status->setText("A selected recording is used by an instrument. Remove that reference first.");return;
        }
        uses+=item.uses;selected.push_back(item);
    }
    if(selected.empty())return;
    const auto rev=revision;
    const auto before=std::make_unique<Song>(w.song);
    QMessageBox box(QMessageBox::Question,"Delete from Project",{},QMessageBox::Yes|QMessageBox::Cancel,this);
    box.setObjectName("confirmProjectDelete");box.setTextFormat(Qt::PlainText);
    box.setText(selected.size()==1?"Delete “"+selected[0].label+"” from this project?":
        QString("Delete %1 items from this project?").arg(selected.size()));
    QString detail=uses?QString("This also removes %1 placement(s) from the arrangement. ").arg(uses):
        "No placements will be removed. ";
    if(selected.front().kind==Audio)detail+="Unused project copies may be cleaned up on save. Original files are never deleted.";
    else detail+="You can undo this change.";
    box.setInformativeText(detail);
    box.setDefaultButton(QMessageBox::Cancel);
    box.button(QMessageBox::Yes)->setText("Delete");
    if(box.exec()!=QMessageBox::Yes || revision!=rev || *before!=w.song)return;
    auto draft=std::make_unique<Song>(w.song);
    for(const auto& item:selected){
        bool removed=item.kind==Patterns?assets::deletePattern(*draft,item.id):
            item.kind==Automation?assets::deleteAutomation(*draft,item.id):assets::deleteAudio(*draft,item.sample);
        if(!removed){w.status->setText("The selection changed. Nothing was deleted.");return;}
    }
    w.roll->cancel();w.arrange->cancel();
    w.song=std::move(*draft);
    if(w.commit(*before)){
        if(selected.front().kind==Audio)w.sound.stopPreview();
        w.status->setText("Deleted from project. Undo restores the items.");
    }
}
void ProjectBrowser::open(const Item& item,assets::Position pos){
    if(item.kind!=Patterns || pos.track<0 || pos.track>=MaxTracks || pos.slot<0 || pos.slot>1)return;
    const auto& track=w.song.tracks[pos.track];
    const auto& clip=track.clips[pos.slot];
    if(!track.active || track.isAudio() || clip.notes.empty() || clip.sourceId()!=item.id)return;
    w.select(pos.track,pos.slot);w.changeView(View::Piano,track.start(pos.slot));
}
void ProjectBrowser::activate(int row){
    if(row<0 || row>=int(items.size()))return;
    const auto item=items[row];
    if(item.kind==Audio){
        if(item.missing())locateRecording(w,item.sample);
        else if(!w.sound.previewSample(item.sample))w.status->setText("Audio preview is unavailable.");
    }else if(!item.uses)w.status->setText(item.kind==Patterns?
        "Place this pattern on an instrument before opening Piano Roll.":"Place this automation on the arrangement to edit it.");
    else if(item.kind==Automation)w.editAutomation(item.id);
    else if(item.tracks.size()==1)open(item,item.tracks.front());
    else menu(list->viewport()->mapToGlobal(list->visualItemRect(list->item(row)).bottomLeft()));
}
int ProjectBrowser::target(const Item& item) const {
    const auto& tr=w.song.tracks[w.track];
    if(item.kind==Audio)return tr.isAudio()?w.track:w.freeTrack();
    if(item.kind==Patterns)return tr.active && !tr.isAudio()?w.track:-1;
    return tr.active?w.track:-1;
}
bool ProjectBrowser::place(Item item,int track,int tick){
    // Work on a snapshot. A failed link (e.g. slides on a drum track) must
    // neither consume an ID nor modify any of the original placements.
    if(!item.placeable() || track>=MaxTracks || track< -1 || tick<0 || tick>=MaxSongTicks)return false;
    if(item.kind==Audio){
        if(track<0)return false;
        ++w.libraryTicket[track];
        return placeAudio(w,track,item.sample,item.label,tick);
    }
    const auto before=std::make_unique<Song>(w.song);
    if(item.kind==Patterns){
        int slot=assets::placePattern(w.song,item.id,track,tick);
        if(slot<0){
            w.song=*before;
            w.status->setText("Use a free pattern slot on an instrument track, away from other patterns.");return false;
        }
        if(!w.commit(*before)){
            w.status->setText("That instrument cannot play this pattern as written. Check slides and note range.");return false;
        }
        w.select(track,slot);
    }else{
        if(!assets::placeAutomation(w.song,item.id,tick,track)){
            w.status->setText("No room for this curve. Check overlaps and the project end.");return false;
        }
        if(!w.commit(*before))return false;
        w.arrange->selectedId=item.id;
    }
    if(w.mode!=View::Arrange)w.changeView(View::Arrange);
    w.arrange->reveal(track,item.kind==Automation?item.id:0);w.arrange->ensureTime(tick);
    return true;
}
void ProjectBrowser::menu(QPoint screen){
    const auto selected=list->selectedItems();
    auto* menu=new QMenu(this);
    if(w.prefs.touch)menu->setStyleSheet("QMenu::item {padding:13px 26px 13px 12px;}");
    menu->setObjectName("projectItemMenu");menu->setAttribute(Qt::WA_DeleteOnClose);
    const auto rev=revision;
    auto add=[this,rev](QMenu* parent,QString title,const char* name,auto op){
        auto* action=parent->addAction(title,this,[this,rev,op]{if(rev==revision)op();});
        action->setObjectName(name);return action;
    };
    if(selected.size()==1){
        const int row=list->row(selected.front());
        const auto item=items.at(row);
        if(item.kind==Patterns && item.tracks.size()>1){
            auto* choices=menu->addMenu("Open in Piano Roll");
            choices->setObjectName("patternTrack");
            for(const auto pos:item.tracks)
                add(choices,trackSlot(w,pos).replace("&","&&"),"patternOpenTrack",[this,item,pos]{open(item,pos);});
        }else{
            QString title=item.kind==Audio?(item.missing()?"Locate recording…":"Preview"):
                item.kind==Patterns?"Open in Piano Roll":"Edit automation…";
            add(menu,title,"projectOpen",[this,row]{activate(row);})->setEnabled(item.kind==Audio || item.uses);
        }
        if(item.placeable()){
            const int dest=target(item);
            auto text=QString("Place at playhead");
            if(item.kind==Audio && dest>=0 && !w.song.tracks[dest].active)text+=" on new audio track";
            else if(dest>=0)text+=" · "+w.trackTitle(dest).replace("&","&&");
            add(menu,text,"projectPlace",[this,item,dest]{
                place(item,dest,std::clamp(w.tick()/Step*Step,0,MaxSongTicks-Step));
            })->setEnabled(dest>=0 || item.kind==Automation);
        }
        if(item.kind==Patterns)add(menu,"Duplicate Pattern","projectDuplicate",[this]{duplicate();});
        menu->addSeparator();
    }
    add(menu,"Select Unused","projectSelectUnused",[this]{selectUnused();});
    const bool protectedAudio=std::any_of(selected.begin(),selected.end(),[&](auto* row){
        return items.at(list->row(row)).samplers>0;
    });
    auto* erase=add(menu,"Delete from Project…","projectDelete",[this]{remove();});
    erase->setEnabled(!selected.isEmpty() && !protectedAudio);
    if(protectedAudio){
        menu->setToolTipsVisible(true);
        erase->setToolTip("A selected recording is used by an instrument. Remove that reference first.");
    }
    menu->popup(screen);
}
void ProjectBrowser::startDrag(){
    const auto selected=list->selectedItems();
    if(selected.size()!=1)return;
    const int row=list->row(selected.front());
    if(!items.at(row).placeable())return;
    dragRow=row;
    QDrag drag(list);auto* data=new QMimeData;
    data->setData(mime,QByteArray::number(revision));
    drag.setMimeData(data);drag.exec(Qt::CopyAction);
    dragRow=-1;
}
bool ProjectBrowser::validDrag(const QDropEvent* e) const {
    return e->source()==list && dragRow>=0 && dragRow<int(items.size()) &&
        e->mimeData()->data(mime)==QByteArray::number(revision);
}
bool ProjectBrowser::acceptsDrop(int track) const {
    if(!dragging() || track<0 || track>=MaxTracks)return false;
    const auto& tr=w.song.tracks[track];
    switch(items.at(dragRow).kind){
    case Audio:return !tr.active || tr.isAudio();
    case Patterns:return tr.active && !tr.isAudio();
    case Automation:return tr.active;
    }
    return false;
}
bool ProjectBrowser::drop(int track,int tick){
    if(!acceptsDrop(track))return false;
    const auto item=items[dragRow];
    return place(item,track,tick);
}
}
