// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "catalog_view.hpp"
#include "plugin_guide.hpp"
#include <QMenu>
#include "window.hpp"
#include "ay_host.hpp"
#include "channels.hpp"
#include "vst_identity.hpp"
#include <QDialog>
#include <QKeyEvent>
#include <QLineEdit>
#include <QInputMethodEvent>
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
        const QColor c=!e->available()?low:selected?ink:dim;
        if(selected){
            p.fillRect(r,floorInk);p.fillRect(r,QColor(amber.red(),amber.green(),amber.blue(),35));p.fillRect(r.left(),r.top(),3,r.height(),amber);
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
    bool external,vst=false;
    QString expectedClass;
    Tab tab=Tab::All;
    QStringList terms;
public:
    Filter(CatalogView* panel,CatalogUse use,bool external)
        :QSortFilterProxyModel(panel),use(use),external(external){}
    void set(Tab scope,QString search,bool vstOnly,const QString& id){
        tab=scope;vst=vstOnly;expectedClass=id;
        terms=search.simplified().split(' ',Qt::SkipEmptyParts);
        invalidateFilter();
    }
    bool matchesName(const Entry& e) const {
        for(const auto& term:terms)
            if(!e.name.contains(term,Qt::CaseInsensitive))return false;
        return true;
    }
    bool unclassified(const Entry& e) const {
        return external && e.available() && e.device==Device::Vst3 &&
               e.role==Role::Unknown && matchesName(e);
    }
    bool filterAcceptsRow(int row,const QModelIndex&) const override {
        const auto* e=static_cast<Library*>(sourceModel())->entry(row);
        if(!e)return false;
        if(e->device==Device::Vst3 && !external)return false;
        if(vst && e->device!=Device::Vst3)return false;
        if(!expectedClass.isEmpty()&&!e->vstClass.isEmpty()&&e->vstClass!=expectedClass)return false;
        // An unknown type is not a wildcard. Native files and unusable
        // packages get their own browser pages, never a picker row.
        if(tab==Tab::Samples){
            if(use!=CatalogUse::Sidebar || e->role!=Role::Sample)return false;
        }else if(tab==Tab::Unavailable){
            if(use!=CatalogUse::Sidebar || e->available() || e->role==Role::Sample)return false;
        }else{
            if(!pluginEntry(*e))return false;
            if((use==CatalogUse::Instrument||tab==Tab::Instruments)&&e->role!=Role::Instrument)return false;
            if((use==CatalogUse::Effect||tab==Tab::Effects)&&e->role!=Role::Effect)return false;
        }
        return matchesName(*e);
    }
};
CatalogView::CatalogView(Window& window,CatalogUse purpose,int channel,bool replacement,bool allowExternal)
    :w(window),use(purpose),fixedBus(channel),replace(replacement){
    setObjectName("catalogView");
    auto layout=column(this,7,5);
    search=new QLineEdit;search->setObjectName("catalogSearch");search->setMaxLength(100);
    search->setClearButtonEnabled(true);search->setPlaceholderText("Search plug-in names");
    search->setAccessibleName(search->placeholderText());search->installEventFilter(this);layout->addWidget(search);
    auto top=new QHBoxLayout;top->setSpacing(3);layout->addLayout(top);
    filter=new Selector;filter->setObjectName("catalogFilter");filter->setAccessibleName("Device category");
    filter->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
    if(use==CatalogUse::Sidebar)filter->addItem("All",int(Tab::All));
    if(use!=CatalogUse::Effect)filter->addItem("Instruments",int(Tab::Instruments));
    if(use!=CatalogUse::Instrument)filter->addItem("Effects",int(Tab::Effects));
    if(use==CatalogUse::Sidebar)filter->addItem("Unavailable",int(Tab::Unavailable));
    top->addWidget(filter,1);
    // A picker already has a fixed role in its title. A single-option
    // category control is redundant, especially in the touch layout.
    if(use!=CatalogUse::Sidebar)filter->hide();
    top->addStretch(use==CatalogUse::Sidebar?0:1);
    if(allowExternal){
        vstFilter=new QToolButton;vstFilter->setObjectName("vstFilter");
        vstFilter->setCheckable(true);vstFilter->setText("VST3");
        vstFilter->setAccessibleName("Show VST3 plug-ins");
        vstFilter->setToolTip("Show installed VST3 plug-ins");
        vstFilter->setStyleSheet("QToolButton{background:palette(button);color:palette(button-text);border:1px solid palette(shadow);"
                                 "border-radius:3px;padding:4px;font-size:11px;}"
                                 "QToolButton:checked{color:palette(highlight);border-color:palette(highlight);}"
                                 "QToolButton:hover, QToolButton:focus{border-color:palette(highlight);}");
        connect(vstFilter,&QToolButton::clicked,this,[this]{focusSearch();});
        top->addWidget(vstFilter);
    }
    refresh=button(top,G::Rescan,"Rescan library",[this]{w.library->scan(w.prefs.folders);},30);
    refresh->setObjectName("refreshCatalog");
    button(top,G::Settings,"Manage plug-in and sample folders",[this]{
        w.settings(samples?SettingsPage::Samples:SettingsPage::Plugins);
    },30)->setObjectName("editCatalog");
    proxy=new Filter(this,use,allowExternal);
    proxy->setSourceModel(w.library);
    results=new QListView;results->setObjectName("catalogResults");results->setAccessibleName("Plug-in results");
    results->setModel(proxy);results->setItemDelegate(new Item(results,w));results->setMouseTracking(true);
    results->setUniformItemSizes(true);results->setFrameShape(QFrame::NoFrame);
    if(use==CatalogUse::Sidebar){
        results->setDragDropMode(QAbstractItemView::DragOnly);results->setDefaultDropAction(Qt::CopyAction);
    }
    results->setEditTriggers(QAbstractItemView::NoEditTriggers);
    results->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setMinimumHeight(72);results->installEventFilter(this);layout->addWidget(results,1);
    noResults=new QWidget;
    auto* hints=column(noResults,0,2);
    hints->addStretch();
    empty=new QLabel;empty->setTextFormat(Qt::PlainText);empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    empty->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    empty->setObjectName("catalogEmpty");
    hints->addWidget(empty);
    guide=pluginGuide();
    guide->setAlignment(Qt::AlignCenter);
    hints->addWidget(guide);
    hints->addStretch();
    layout->addWidget(noResults,1);
    if(use!=CatalogUse::Sidebar && allowExternal){
        unidentified=new QPushButton("Unclassified VST3…");
        unidentified->setObjectName("legacyVst");
        unidentified->setAutoDefault(false);
        unidentified->setToolTip("Choose a VST3 with no declared type. The worker checks it only after confirmation.");
        connect(unidentified,&QPushButton::clicked,this,&CatalogView::chooseUnclassified);
        layout->addWidget(unidentified);
    }
    if(use==CatalogUse::Sidebar){
        recover=new QPushButton;recover->setObjectName("relinkVst");
        recover->setAutoDefault(false);layout->addWidget(recover);
        connect(recover,&QPushButton::clicked,this,[this]{
            const int t=bus();
            if(t<0||t>=devices::Master)return;
            const auto& track=w.song.tracks[t];
            if(w.ay->missing(t))w.ay->relink(t);
            else if(track.external.binding&&!w.trustedVst.contains(approvalKey(*track.external.binding)))
                w.chooseVst(t);
            else if(track.externalFx.source.binding&&!w.trustedVst.contains(approvalKey(*track.externalFx.source.binding)))
                w.chooseVstFx(t);
        });
    }
    action=new QPushButton;action->setObjectName("catalogApply");action->setAutoDefault(false);
    if(use==CatalogUse::Sidebar){
        auto actions=new QHBoxLayout;actions->setSpacing(4);layout->addLayout(actions);
        action->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        actions->addWidget(action,2);
        replaceTrack=new QPushButton;
        replaceTrack->setObjectName("catalogReplace");
        replaceTrack->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        replaceTrack->setAutoDefault(false);
        actions->addWidget(replaceTrack,3);
        connect(replaceTrack,&QPushButton::clicked,this,[this]{activate(true);});
    }else layout->addWidget(action);
    auto apply=[this]{
        const auto scope=samples?Tab::Samples:Tab(filter->currentData().toInt());
        proxy->set(scope,search->text(),!samples&&vstFilter&&vstFilter->isChecked(),relinkClass);resetList();
    };
    connect(search,&QLineEdit::textChanged,this,apply);
    connect(filter,&QComboBox::currentIndexChanged,this,apply);
    if(vstFilter)connect(vstFilter,&QToolButton::toggled,this,apply);
    connect(proxy,&QAbstractItemModel::modelReset,this,&CatalogView::resetList);
    connect(results->selectionModel(),&QItemSelectionModel::currentChanged,this,[this]{sync();});
    connect(results->selectionModel(),&QItemSelectionModel::selectionChanged,this,[this]{sync();});
    connect(results,&QListView::activated,this,[this](const QModelIndex&){activate();});
    connect(action,&QPushButton::clicked,this,[this]{activate();});
    setFocusProxy(search);applyDensity();apply();
}
void CatalogView::applyDensity(){
    bool touch=w.prefs.touch;
    for(QWidget* control:{static_cast<QWidget*>(search),static_cast<QWidget*>(filter),static_cast<QWidget*>(action)})
        control->setMinimumHeight(touch?44:32);
    if(recover)recover->setMinimumHeight(touch?44:32);
    if(unidentified)unidentified->setMinimumHeight(touch?44:32);
    guide->setMinimumHeight(touch?44:32);
    if(replaceTrack)replaceTrack->setMinimumHeight(touch?44:32);
    if(vstFilter)vstFilter->setFixedSize(touch?48:42,touch?44:32);
    if(touch)QScroller::grabGesture(results->viewport(),QScroller::TouchGesture);
    else QScroller::ungrabGesture(results->viewport());
    results->setUniformItemSizes(false);results->setUniformItemSizes(true);results->doItemsLayout();
}
void CatalogView::showVst3(QString expectedClass){
    if(!vstFilter)return;
    relinkClass=std::move(expectedClass);
    if(!relinkClass.isEmpty()){
        // Relinking must not accidentally convert a saved patch into a
        // different native sound, even if the scope control is changed.
        vstFilter->setEnabled(false);
    }
    vstFilter->setChecked(true);
}
void CatalogView::showSamples(bool on){
    if(use!=CatalogUse::Sidebar || samples==on)return;
    samples=on;
    filter->setVisible(!on);
    if(vstFilter)vstFilter->setVisible(!on);
    search->setPlaceholderText(on?"Search WAV and SF2":"Search plug-in names");
    search->setAccessibleName(search->placeholderText());
    results->setAccessibleName(on?"Sample files":"Plug-in results");
    search->clear();
    proxy->set(on?Tab::Samples:Tab(filter->currentData().toInt()),{},!on&&vstFilter&&vstFilter->isChecked(),{});
    resetList();
}
void CatalogView::chooseUnclassified(){
    if(!unidentified || !unidentified->isEnabled() || !choose || w.library->scanning())return;
    // Keep pre-moduleinfo bundles usable without silently claiming that
    // one unknown binary is an instrument and an effect. The user must
    // explicitly choose an unclassified file and approve the worker.
    auto* menu=new QMenu(this);
    menu->setObjectName("unclassifiedMenu");menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setToolTipsVisible(true);
    menu->addSection(use==CatalogUse::Effect?"Try as effect":"Try as instrument");
    int shown=0;
    for(int row=0;row<w.library->rowCount();++row){
        const auto* e=w.library->entry(row);
        if(!proxy->unclassified(*e))continue;
        if(++shown>100){
            menu->addAction("Refine the search for more results")->setEnabled(false);
            break;
        }
        auto* action=menu->addAction(QString(e->name).replace("&","&&"));
        action->setToolTip(e->location.toHtmlEscaped());action->setData(e->key);
        connect(action,&QAction::triggered,this,[this,index=QPersistentModelIndex(w.library->index(row,0))]{
            if(!index.isValid() || w.library->scanning() || !unidentified->isEnabled())return;
            auto item=*w.library->entry(index.row());
            if(!proxy->unclassified(item))return;
            item.role=use==CatalogUse::Effect?Role::Effect:Role::Instrument;
            choose(std::move(item),bus());
        });
    }
    menu->popup(unidentified->mapToGlobal(QPoint(0,unidentified->height())));
}
void CatalogView::focusSearch(){search->setFocus();search->selectAll();}
bool CatalogView::eventFilter(QObject* obj,QEvent* ev){
    if(obj==search){
        if(ev->type()==QEvent::InputMethod){
            composing=!static_cast<QInputMethodEvent*>(ev)->preeditString().isEmpty();
            sync();
        }
        if(ev->type()==QEvent::FocusOut && composing){composing=false;sync();}
        if(ev->type()==QEvent::ShortcutOverride){
            const auto k=static_cast<QKeyEvent*>(ev)->key();
            if(k==Qt::Key_Delete || k==Qt::Key_Space || k==Qt::Key_Home || k==Qt::Key_End){
                ev->accept();return true;
            }
        }
        if(composing)return QWidget::eventFilter(obj,ev);
    }
    if(ev->type()==QEvent::KeyPress){
        auto* press=static_cast<QKeyEvent*>(ev);
        const auto key=press->key();
        if(key==Qt::Key_Return||key==Qt::Key_Enter){
            // Enter never replaces an existing source in the general browser.
            if(!press->isAutoRepeat())activate();
            return true;
        }
        if(key==Qt::Key_Down&&obj==search){
            if(proxy->rowCount() && !selected())results->setCurrentIndex(proxy->index(0,0));
            results->setFocus();return true;
        }
        if(key==Qt::Key_Up&&obj==results&&results->currentIndex().row()<=0){focusSearch();return true;}
    }
    return QWidget::eventFilter(obj,ev);
}
int CatalogView::bus() const {
    return fixedBus>=0?fixedBus:w.mode==View::Mixer?w.mixer->selectedBus():w.track;
}
const Entry* CatalogView::selected() const {
    if(!results->selectionModel()->isSelected(results->currentIndex()))return nullptr;
    auto src=proxy->mapToSource(results->currentIndex());
    return src.isValid()?w.library->entry(src.row()):nullptr;
}
bool CatalogView::asEffect(const Entry& e) const {
    return e.role==Role::Effect;
}
void CatalogView::previewDrop(bool active){
    // During a drag, only the hovered playlist lane is the destination. Do
    // not show a second "Replace" address belonging to the sidebar selection.
    if(!replaceTrack || dragging==active)return;
    dragging=active;
    for(auto* b:{action,replaceTrack}){
        auto policy=b->sizePolicy();
        policy.setRetainSizeWhenHidden(active && !b->isHidden());
        b->setSizePolicy(policy);
    }
    sync();
}
void CatalogView::sync(){
    const auto* e=selected();
    int target=bus();
    const bool effect=e&&asEffect(*e);
    if(unidentified){
        const bool canInsert=use!=CatalogUse::Effect ||
            (target>=0 && target<devices::Master && channelVisible(w.song,target) &&
             !w.song.rack.instruments[target].midiPort && !w.song.tracks[target].ay.binding);
        unidentified->setEnabled(canInsert && !composing && !w.library->scanning());
    }
    if(recover){
        bool missingInstrument=false,missingFx=false;
        if(target>=0&&target<devices::Master){
            const auto& track=w.song.tracks[target];
            missingInstrument=track.external.binding&&!w.trustedVst.contains(approvalKey(*track.external.binding));
            missingFx=track.externalFx.source.binding&&!w.trustedVst.contains(approvalKey(*track.externalFx.source.binding));
        }
        const bool missingNative=w.ay->missing(target);
        recover->setVisible(!samples && (missingNative || missingInstrument || missingFx));
        if(missingNative){recover->setText("Relink AYPLUG instrument…");recover->setToolTip("Recover the saved preset without replacing it");}
        else if(missingInstrument||missingFx){
            recover->setText(missingInstrument?"Relink VST3 instrument…":"Relink VST3 effect…");
            recover->setToolTip("Recover the saved patch without replacing it");
        }
    }
    const bool add=use==CatalogUse::Sidebar && !effect;
    const bool offer=add && e && e->available() && target>=0 && target<devices::Master &&
                     channelVisible(w.song,target);
    if(replaceTrack){
        replaceTrack->setVisible(offer && !dragging);
        replaceTrack->setEnabled(offer && !composing && !w.library->scanning());
        if(offer){
            const auto dest=channelName(w.song,target);
            const auto label="Replace · "+dest;
            replaceTrack->setAccessibleName(label);
            replaceTrack->setToolTip(("Replace the instrument on "+dest+". Keep its notes and effects.").toHtmlEscaped());
            const int available=std::max(80,(width()-18)*3/5-18);
            replaceTrack->setText(replaceTrack->fontMetrics().elidedText(label,Qt::ElideRight,available));
        }
    }
    if(add)target=w.freeTrack();
    QString issue;
    if(w.library->scanning())issue="Scanning folders…";
    else if(composing)issue="Finish typing to choose a sound.";
    else if(!e)issue="Choose a sound or effect.";
    else if(add && target<0)issue="All 16 tracks are in use.";
    else if(!e->available())issue=e->reason;
    else if(target<0 || target>=int(w.song.rack.bus.size()))issue="Choose a track first.";
    else if(!effect&&target>=devices::Master)issue="Choose a track to add an instrument.";
    else if(effect && e->device==Device::Ayplug && e->ayId!="org.ayaori.neptunia")issue="Unsupported external effect profile.";
    else if(effect&&!channelVisible(w.song,target))issue="Add an instrument track first.";
    else if(effect && target>=devices::Master && e->device!=Device::Ayplug && e->device!=Device::Insert)issue="External inserts are available on instrument tracks only.";
    else if(effect && target<devices::Master && w.song.rack.instruments[target].midiPort)issue="MIDI Out sends notes only.";
    else if(effect && e->device==Device::Vst3 && w.song.tracks[target].ay.binding)issue="Use Mixer tools on AyPlug instrument tracks.";
    action->setToolTip(issue.toHtmlEscaped());action->setAccessibleDescription(issue);
    action->setEnabled(issue.isEmpty());
    const bool fresh=!effect&&!channelVisible(w.song,target);
    const auto caption=!issue.isEmpty()?(add && target<0?QString("Full"):QString("Unavailable")):
        fresh?(add?QString("Add track"):QString("Add instrument track")):
        QString(!relinkClass.isEmpty()?"Relink · %1":replace||!effect?"Replace · %1":
                "Add FX to %1").arg(channelName(w.song,target));
    action->setAccessibleName(caption);
    const int available=offer?std::max(65,(width()-18)*2/5-14):std::max(72,width()-40);
    action->setText(action->fontMetrics().elidedText(caption,Qt::ElideRight,available));
    action->setVisible(e && !dragging);
}
void CatalogView::resetList(){
    auto n=proxy->rowCount();auto& warnings=w.library->warnings();
    refresh->setToolTip(warnings.isEmpty()?"Rescan library":warnings.join("\n").toHtmlEscaped());
    refresh->setAccessibleDescription(warnings.join("\n"));
    results->setVisible(n!=0);noResults->setVisible(!n);
    const bool vst=!samples && vstFilter && vstFilter->isChecked();
    const bool scanning=w.library->scanning();
    const bool restricted=use==CatalogUse::Effect && !vstFilter;
    const bool unavailable=!samples && Tab(filter->currentData().toInt())==Tab::Unavailable;
    const bool searchActive=!search->text().trimmed().isEmpty();
    bool unknown=false;
    if(unidentified){
        for(int i=0;i<w.library->rowCount()&&!unknown;++i){
            unknown=proxy->unclassified(*w.library->entry(i));
        }
        unidentified->setVisible(!scanning && unknown);
    }
    guide->setVisible(!samples && !n && !scanning && !restricted && !unavailable);
    empty->setText(scanning?"Scanning folders…":
        restricted?(searchActive?"No matching effects":"No compatible AyPlug effects found.\nUse the gear to add a plug-in folder.") :
        unknown?"No matching plug-ins declare their type.\nCheck Unclassified VST3 below.":
        searchActive?"No matches":unavailable?"No unavailable plug-ins":
        samples?"No sample files found.\nUse the gear to add a folder.":
        vst?"No VST3 plug-ins found.\nUse the gear to add a folder.":
        use==CatalogUse::Effect?"No compatible effect plug-ins found.\nUse the gear to add a folder.":
        use==CatalogUse::Instrument?"No instrument plug-ins found.\nUse the gear to add a folder.":
        "No plug-ins found.\nUse the gear to add a folder.");
    const bool initial=use==CatalogUse::Sidebar && !searchActive &&
                       (samples || (Tab(filter->currentData().toInt())==Tab::All && !vst));
    results->setCurrentIndex(initial?QModelIndex{}:proxy->index(0,0));results->scrollToTop();sync();
}
void CatalogView::activate(bool explicitReplacement){
    sync();
    auto* entry=selected();
    if(dragging||!choose||!entry||!entry->available()||composing||w.library->scanning())return;
    if(explicitReplacement){
        if(!replaceTrack || !replaceTrack->isVisible() || !replaceTrack->isEnabled())return;
    }else if(!action->isEnabled())return;
    const auto target=use==CatalogUse::Sidebar && !asEffect(*entry) && !explicitReplacement?w.freeTrack():bus();
    if(target<0)return;
    choose(*entry,target);
}
} // namespace ui
