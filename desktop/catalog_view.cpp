// SPDX-License-Identifier: GPL-3.0-only
#include "catalog_view.hpp"
#include "window.hpp"
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QScroller>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>

namespace ui {
namespace {
enum class Tab { All, Instruments, Effects, Samples, Unavailable };
class Item final : public QStyledItemDelegate {
    const Window& w;
public:
    Item(QObject* parent,Window& window):QStyledItemDelegate(parent),w(window){}
    QSize sizeHint(const QStyleOptionViewItem&,const QModelIndex&) const override {
        return {120,w.prefs.touch?44:29};
    }
    void paint(QPainter* brush,const QStyleOptionViewItem& opt,const QModelIndex& idx) const override {
        auto src=static_cast<const QSortFilterProxyModel*>(idx.model())->mapToSource(idx);
        const auto* e=w.library->entry(src.row());
        if(!e)return;
        auto& p=*brush;
        p.save();const auto r=opt.rect;p.setClipRect(r);
        const bool selected=opt.state&QStyle::State_Selected;
        const QColor c=!e->available()?low:e->role==Role::Effect?sea:e->role==Role::Sample?blue:violet;
        if(selected){
            p.fillRect(r,QColor("#42372b"));p.fillRect(r.left(),r.top(),3,r.height(),amber);
        }else if(opt.state&QStyle::State_MouseOver)p.fillRect(r,slab);
        const auto mark=e->role==Role::Instrument?G::Piano:e->role==Role::Effect?G::Mixer:
                        e->role==Role::Sample?G::Sound:G::More;
        const int y=r.center().y();
        glyph(p,mark,QRectF(r.left()+8,y-7,15,15),c);
        auto available=e->available();
        // One text row, even in a narrow side panel. Metadata and failure
        // details are in the tooltip and accessible text, not subtitles.
        const QRect label=r.adjusted(31,0,-8,0);
        const auto font=type(13,selected);
        text(p,label,QFontMetrics(font).elidedText(e->name,Qt::ElideMiddle,label.width()),
             !available?low:selected?amber:ink,13,selected);
        p.restore();
    }
};
}
class CatalogView::Filter final : public QSortFilterProxyModel {
    CatalogUse use;
    Tab tab=Tab::All;
    QStringList terms;
public:
    Filter(CatalogView* panel,CatalogUse use):QSortFilterProxyModel(panel),use(use){}
    void set(Tab scope,QString search){
        tab=scope;
        terms=search.simplified().split(' ',Qt::SkipEmptyParts);
        invalidateFilter();
    }
    bool filterAcceptsRow(int row,const QModelIndex&) const override {
        const auto* e=static_cast<Library*>(sourceModel())->entry(row);
        if(!e)return false;
        if(use==CatalogUse::Effect&&e->role!=Role::Effect&&e->role!=Role::Unknown)return false;
        if(use==CatalogUse::Instrument&&e->role==Role::Effect)return false;
        if(tab==Tab::Instruments&&e->role!=Role::Instrument)return false;
        if(tab==Tab::Effects&&e->role!=Role::Effect)return false;
        if(tab==Tab::Samples&&e->role!=Role::Sample)return false;
        if(tab==Tab::Unavailable&&e->available())return false;
        for(const auto& term:terms)
            if(!e->name.contains(term,Qt::CaseInsensitive)&&!e->category.contains(term,Qt::CaseInsensitive)
               &&!e->detail.contains(term,Qt::CaseInsensitive))return false;
        return true;
    }
};
CatalogView::CatalogView(Window& window,CatalogUse purpose,int channel,bool replacement)
    :w(window),use(purpose),fixedBus(channel),replace(replacement){
    setObjectName("catalogView");
    auto layout=column(this,7,5);
    search=new QLineEdit;search->setObjectName("catalogSearch");search->setMaxLength(100);
    search->setClearButtonEnabled(true);search->setPlaceholderText("Search devices and sounds");
    search->setAccessibleName("Search devices and sounds");search->installEventFilter(this);layout->addWidget(search);
    auto top=new QHBoxLayout;top->setSpacing(3);layout->addLayout(top);
    filter=new QComboBox;filter->setObjectName("catalogFilter");filter->setAccessibleName("Device category");
    filter->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    if(use!=CatalogUse::Effect)filter->addItem(use==CatalogUse::Sidebar?"All devices":"All sounds",int(Tab::All));
    if(use!=CatalogUse::Effect)filter->addItem("Instruments",int(Tab::Instruments));
    if(use!=CatalogUse::Instrument)filter->addItem("Effects",int(Tab::Effects));
    if(use!=CatalogUse::Effect)filter->addItem("Samples",int(Tab::Samples));
    filter->addItem("Unavailable",int(Tab::Unavailable));
    top->addWidget(filter,1);
    refresh=button(top,G::Loop,"Rescan library",[this]{w.library->scan(w.prefs.folders);},30);
    refresh->setObjectName("refreshCatalog");
    button(top,G::Settings,"Manage search folders",[this]{w.settings(true);},30)->setObjectName("editCatalog");
    proxy=new Filter(this,use);proxy->setSourceModel(w.library);
    results=new QListView;results->setObjectName("catalogResults");results->setAccessibleName("Device results");
    results->setModel(proxy);results->setItemDelegate(new Item(results,w));results->setMouseTracking(true);
    results->setUniformItemSizes(true);results->setFrameShape(QFrame::NoFrame);
    if(use==CatalogUse::Sidebar){
        results->setDragDropMode(QAbstractItemView::DragOnly);results->setDefaultDropAction(Qt::CopyAction);
    }
    results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setMinimumHeight(72);results->installEventFilter(this);layout->addWidget(results,1);
    empty=new QLabel;empty->setTextFormat(Qt::PlainText);empty->setAlignment(Qt::AlignCenter);
    empty->setStyleSheet("color:#aab1bb;");empty->setWordWrap(true);
    empty->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    layout->addWidget(empty,1);
    action=new QPushButton;action->setObjectName("catalogApply");action->setAutoDefault(false);
    action->setStyleSheet("QPushButton:enabled{color:#191c20;background:#ffb85a;font-weight:600}"
                          "QPushButton:hover:enabled{background:#ffcb88}");
    layout->addWidget(action);
    auto apply=[this]{
        proxy->set(Tab(filter->currentData().toInt()),search->text());resetList();
    };
    connect(search,&QLineEdit::textChanged,this,apply);
    connect(filter,&QComboBox::currentIndexChanged,this,apply);
    connect(proxy,&QAbstractItemModel::modelReset,this,&CatalogView::resetList);
    connect(results->selectionModel(),&QItemSelectionModel::currentChanged,this,[this]{sync();});
    connect(results,&QListView::activated,this,[this](const QModelIndex&){activate();});
    connect(action,&QPushButton::clicked,this,[this]{activate();});
    setFocusProxy(search);applyDensity();apply();
}
void CatalogView::applyDensity(){
    bool touch=w.prefs.touch;
    for(QWidget* control:{static_cast<QWidget*>(search),static_cast<QWidget*>(filter),static_cast<QWidget*>(action)})
        control->setMinimumHeight(touch?44:32);
    if(touch)QScroller::grabGesture(results->viewport(),QScroller::TouchGesture);
    else QScroller::ungrabGesture(results->viewport());
    results->setUniformItemSizes(false);results->setUniformItemSizes(true);results->doItemsLayout();
}
void CatalogView::focusSearch(){search->setFocus();search->selectAll();}
bool CatalogView::eventFilter(QObject* obj,QEvent* ev){
    if(ev->type()==QEvent::KeyPress){
        const auto key=static_cast<QKeyEvent*>(ev)->key();
        if(key==Qt::Key_Return||key==Qt::Key_Enter){activate();return true;}
        if(key==Qt::Key_Down&&obj==search){results->setFocus();return true;}
        if(key==Qt::Key_Up&&obj==results&&results->currentIndex().row()<=0){focusSearch();return true;}
    }
    return QWidget::eventFilter(obj,ev);
}
int CatalogView::bus() const {
    return fixedBus>=0?fixedBus:w.mode==View::Mixer?w.mixer->selectedBus():w.track;
}
const Entry* CatalogView::selected() const {
    auto src=proxy->mapToSource(results->currentIndex());
    return src.isValid()?w.library->entry(src.row()):nullptr;
}
void CatalogView::sync(){
    const auto* e=selected();
    int target=bus();
    bool effect=e&&e->role==Role::Effect;
    QString issue;
    if(!e)issue=w.library->scanning()?"Scanning folders…":"No matches. Change the filter or add a folder.";
    else if(!e->available())issue=e->reason;
    else if(!effect&&target==3)issue="Choose a track to add an instrument.";
    else if(effect&&!replace&&w.song.rack.bus[target].full())issue="All 16 FX slots are in use.";
    action->setToolTip(issue.toHtmlEscaped());action->setAccessibleDescription(issue);
    action->setEnabled(issue.isEmpty());
    action->setText(!issue.isEmpty()?"Unavailable":QString(replace?"Replace on %1":effect?"Add FX to %1":"Load on %1").arg(trackName[target]));
}
void CatalogView::resetList(){
    auto n=proxy->rowCount();auto& warnings=w.library->warnings();
    refresh->setToolTip(warnings.isEmpty()?"Rescan library":warnings.join("\n").toHtmlEscaped());
    refresh->setAccessibleDescription(warnings.join("\n"));
    results->setVisible(n!=0);empty->setVisible(!n);
    empty->setText(w.library->scanning()?"Scanning folders…":"No matches");
    results->setCurrentIndex(proxy->index(0,0));results->scrollToTop();sync();
}
void CatalogView::activate(){
    sync();
    auto* entry=selected();
    if(choose&&entry&&action->isEnabled())choose(*entry,bus());
}
} // namespace ui
