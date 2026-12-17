// SPDX-License-Identifier: GPL-3.0-only
#include "device_rack.hpp"
#include "finish_art.hpp"
#include "graphs.hpp"
#include "insert_list.hpp"
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QMenu>
#include "../factory_bank.hpp"
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimer>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>
#include <optional>

// Force registration from the static resource library.
static void rackResources() { Q_INIT_RESOURCE(controls); }

namespace ayaori::devices {
using namespace ui;
namespace {
QString qstr(std::string_view value) { return QString::fromUtf8(value.data(),qsizetype(value.size())); }
const std::array<int,16> gridTimes{80,120,160,180,240,320,360,480,640,720,960,1280,1440,1920,2880,3840};
QHBoxLayout* row(int gap=6) {
    auto* layout = new QHBoxLayout;
    layout->setSpacing(gap);
    layout->setContentsMargins(0,0,0,0);
    return layout;
}
QLabel* caption(QString name, QColor color=muted, int px=13) {
    auto* label = new QLabel(name);
    label->setTextFormat(Qt::PlainText);
    label->setFont(type(px,QFont::Medium));
    label->setStyleSheet("color:"+color.name()+";");
    return label;
}
QComboBox* selector(const QString& name) {
    auto* c = new QComboBox;
    c->setObjectName(name);
    c->setAccessibleName(name);
    c->setMinimumHeight(36);
    c->setMinimumContentsLength(1);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
    c->setFont(type(13,QFont::Medium));
    return c;
}
DialSpec gain(QString title, int low, int high, int normal=0) {
    return {title,low,high,normal,10," dB",false,signedDb,5};
}
DialSpec percent(QString title, int normal, int high=100) {
    return {title,0,high,normal,1," %"};
}
std::filesystem::path nativePath(const QString& path) {
#ifdef _WIN32
    return path.toStdWString();
#else
    return path.toStdString();
#endif
}
}

struct DeviceRack::Private {
    DeviceRack* owner;
    History* session{};
    std::function<void()> changed, preview;
    std::function<void(int,int,int)> hit;
    std::function<void(bool,int,int,bool)> hostCatalog;
    InstalledEffects installed;
    std::function<void(int)> editKinu;
    bool midiPage{},panelOnly{};
    View view;
    Page page = Page::Instrument;
    std::optional<Song> before;
    QVBoxLayout* root;
    QWidget* content{};
    QWidget *strip{}, *filler{};
    InsertList *list{};
    Button *expand{}, *instrumentTab{}, *addButton{}, *nextInsert{};
    QWidget *chainMonitor{};
    std::array<int,BusCount> selected{};
    int boundIndex=-1;
    QBoxLayout* eqRow{};
    std::vector<QBoxLayout*> latches;
    Button* power{};
    QLabel* status{};
    MiniMeter* meter{};
    Plot* graph{};
    std::vector<Dial*> dials;
    QVBoxLayout* body{};
    std::vector<std::function<void()>> bindings;
    QTimer previewTimer;
    std::function<std::function<void()>(int,int,bool,int)> slotCapture;
    bool browsing{}, rebuilding{};

    explicit Private(DeviceRack* widget) : owner(widget), root(new QVBoxLayout(widget)) {
        root->setContentsMargins(0,0,0,0);
        root->setSpacing(0);
        previewTimer.setInterval(35);
        previewTimer.setSingleShot(true);
        QObject::connect(&previewTimer,&QTimer::timeout,owner,[this] {
            if (before && preview && song().valid()) preview();
        });
        owner->setObjectName("deviceRack");
        owner->setAttribute(Qt::WA_StyledBackground);
        owner->setMinimumSize(320,480);
        owner->setFont(type(13));
        auto style=QStringLiteral(
            "#deviceRack { background:#24282e; color:#eef0f3; }"
            "#chainHeader { background:#191c20; }"
            "#rackHeader { background:#2b3037; border-bottom:1px solid #13161a; }"
            "#deviceRack QComboBox, #deviceRack QDoubleSpinBox { background:#191c20; color:#eef0f3;"
            "border:1px solid #101317; border-radius:3px; padding:2px 6px; selection-background-color:#75522e; }"
            "#deviceRack QComboBox:focus, #deviceRack QDoubleSpinBox:focus { border-color:#ffb85a; }"
            "#deviceRack QComboBox:disabled { color:#77818c; }"
            "#deviceRack QComboBox QAbstractItemView { background:#191c20; color:#eef0f3;"
            "selection-background-color:#53402b; selection-color:#ffce84; }"
            "#deviceRack QSpinBox { background:#191c20; color:#eef0f3; border:1px solid #ffb85a; }");
        if (QGuiApplication::palette().window().color().lightness()<120) {
            style.replace("#24282e","palette(window)").replace("#191c20","palette(base)")
                 .replace("#2b3037","palette(button)").replace("#ffb85a","palette(highlight)");
        }
        owner->setStyleSheet(style);
        makeStrip();
    }
    Song& song() const { return session->song; }
    FxBus& bus() const { return song().rack.bus[view.bus]; }
    Instrument& instrument() const { return song().rack.instruments[view.bus]; }
    // A Studio chain never embeds another plug-in editor. An empty
    // instrument track should not silently acquire a factory SoundFont.
    bool chainOnly() const { return view.bus>=Master || bool(list->activate); }
    int& selection() { return selected[view.bus]; }
    Slot* current() const { return bus().find(view.slotId); }
    bool enabled() const {
        return page==Page::Instrument ? instrument().enabled : current() && current()->enabled();
    }
    void choose(int id) {
        if (!session || (!id && chainOnly()) || (id && !bus().find(id))) return;
        finish(true);
        selection()=id;
        browsing=false;
        refresh();
        list->reveal(id);
    }
    void add(Fx type,int anchor=0,bool replace=false,int position=-1) {
        if (!session || (anchor && !bus().find(anchor))) return;
        change([&]{
            const int id=replace?bus().replace(anchor,type)
                :position>=0?bus().insertAtRow(position,type)
                :bus().insert(anchor?bus().index(anchor):bus().count,type);
            if (id) selection()=id;
        });
        list->reveal(selection());
    }
    void duplicate(int id) {
        change([&]{
            int copy=bus().duplicate(id);
            if (copy) selection()=copy;
        });
        list->reveal(selection());
    }
    void remove(int id) {
        change([&] {
            const int row=bus().index(id);
            if (!bus().remove(id,bool(list->activate))) return;
            if (selection()==id)
                selection()=bus().count ? bus().entries[std::min(row,bus().count-1)].id : 0;
        });
    }
    void reorder(int id,int to) {
        if (to<0 || to>=bus().count || bus().index(id)==to) return;
        change([&] {if(bus().move(id,to)) selection()=id;});
        list->reveal(id);
    }
    void toggle(int id) {
        if (auto* s=bus().find(id)) change([&] {s->power(!s->enabled());});
    }
    QMenu* popup(QString name) {
        auto* menu=new QMenu(owner);
        menu->setObjectName(name);
        menu->setFont(type(13,QFont::Medium));
        menu->setAttribute(Qt::WA_DeleteOnClose);
        const auto colors=QGuiApplication::palette();
        const auto material=studioLightFinish(colors);
        menu->setStyleSheet(material
            ? "QMenu{background:palette(base);border:1px solid palette(mid);color:palette(window-text);padding:6px;}"
              "QMenu::item{padding:7px 25px 7px 10px;min-width:170px;border-radius:3px;}"
              "QMenu::item:selected{background:palette(button);color:palette(highlight);}"
              "QMenu::separator{height:1px;background:palette(mid);margin:4px;}"
            : "QMenu{background:#24282e;border:1px solid #49515c;color:#eef0f3;padding:6px;}"
            "QMenu::item{padding:7px 25px 7px 10px;min-width:170px;border-radius:3px;}"
            "QMenu::item:disabled{color:#8e99a5;}"
            "QMenu::item:selected{background:#494034;color:#ffca81;}"
            "QMenu::separator{height:1px;background:#414850;margin:4px;}");
        return menu;
    }
    void catalog(QPoint pt,int anchor=0,bool replace=false,int position=-1) {
        if (!session || (!replace && bus().full())) return;
        if(hostCatalog && !list->activate){hostCatalog(true,view.bus,anchor,replace);return;}
        auto* menu=popup(list->activate?"mixerTools":"fxCatalog");
        const int channel=view.bus;
        if(installed)installed(menu,channel,anchor,replace,position);
        std::string_view previous;
        for(const auto& item:FxCatalog) {
            // Existing Neptunia instances remain editable, but it is a separate
            // download, not a component of the Studio mixer utility menu.
            if(list->activate && item.type==Fx::Neptunia)continue;
            if(item.latencyFrames && item.type!=Fx::Neptunia) continue;
            if(item.category!=previous) {
                if (!previous.empty()) menu->addSeparator();
                auto* category=menu->addAction(qstr(item.category).toUpper());
                category->setFont(type(11,QFont::DemiBold));
                category->setEnabled(false);
                previous=item.category;
            }
            auto* action=menu->addAction(qstr(item.name));
            action->setObjectName("add_"+qstr(item.key));
            action->setToolTip(qstr(item.detail));
            QObject::connect(action,&QAction::triggered,owner,[this,channel,kind=item.type,anchor,replace,position]{
                if (session && channel==view.bus) add(kind,anchor,replace,position);
            });
        }
        // Open within the host's right edge even if the screen is wider.
        const int right=owner->mapToGlobal(QPoint(owner->width()-7,0)).x();
        pt.setX(std::min(pt.x(),right-menu->sizeHint().width()));
        menu->popup(pt);
    }
    void actions(int id,QPoint point) {
        if (!bus().find(id)) return;
        auto* menu=popup("fxOptions");
        auto item=[&](QString label,QString key,bool on,std::function<void()> fn){
            auto* a=menu->addAction(label);
            a->setObjectName(key);
            a->setEnabled(on);
            QObject::connect(a,&QAction::triggered,owner,[this,channel=view.bus,id,f=std::move(fn)]{
                if (session && view.bus==channel && bus().find(id)) f();
            });
        };
        item("Insert before…","fxInsert",!bus().full(),[=,this]{catalog(point,id);});
        item("Replace…","fxReplace",bus().nextId<MaxFxId,[=,this]{catalog(point,id,true);});
        item("Duplicate","fxDuplicate",!bus().full(),[this,id]{duplicate(id);});
        menu->addSeparator();
        item("Move up","fxUp",bus().index(id)>0,[this,id]{reorder(id,bus().index(id)-1);});
        item("Move down","fxDown",bus().index(id)+1<bus().count,[this,id]{reorder(id,bus().index(id)+1);});
        menu->addSeparator();
        item("Remove","fxRemove",true,[this,id]{remove(id);});
        const int right=owner->mapToGlobal(QPoint(owner->width()-7,0)).x();
        point.setX(std::min(point.x(),right-menu->sizeHint().width()));
        menu->popup(point);
    }
    void makeStrip() {
        auto* header=new QWidget(owner);
        header->setObjectName("chainHeader");
        header->setAttribute(Qt::WA_StyledBackground);
        auto* row=new QHBoxLayout(header);
        row->setSpacing(4); row->setContentsMargins(0,0,6,0);
        instrumentTab=button("Instrument",Button::Tab,"tab_instrument",[this]{choose(0);});
        row->addWidget(instrumentTab,2);
        expand=button("FX",Button::Tab,"fxView",[this] {
            if(list->activate){
                if(!selection() && bus().count)choose(bus().entries[0].id);
                list->setFocus(Qt::TabFocusReason);
                list->reveal(selection());
                return;
            }
            browsing=!browsing;
            refresh();
            list->reveal(selection());
        });
        expand->setToolTip("Show full effects chain or return to editor");
        row->addWidget(expand,2);
        addButton=button("+  Add FX",Button::Key,"addFx",[this] {
            catalog(addButton->mapToGlobal(QPoint(0,addButton->height())));
        });
        addButton->setFixedWidth(94);
        row->addWidget(addButton);
        strip=header;
        root->addWidget(strip);
        list=new InsertList(edits(),owner);
        list->choose=[this](int id){choose(id);};
        list->power=[this](int id){toggle(id);};
        list->remove=[this](int id){remove(id);};
        list->duplicate=[this](int id){duplicate(id);};
        list->reorder=[this](int id,int to){reorder(id,to);};
        list->menu=[this](int id,QPoint p){actions(id,p);};
        root->addWidget(list);
        nextInsert=button("",Button::Available,"nextInsert",[this] {
            if(session && !bus().full())
                catalog(nextInsert->mapToGlobal(QPoint(0,nextInsert->height())),0,false,
                        list->activate?nextInsert->property("fxRow").toInt():-1);
        });
        // Return opens the picker for the focused free slot only. Occupied
        // slots handle Return in InsertList and show their own controls.
        for(auto* opener:{nextInsert,addButton})for(auto key:{Qt::Key_Return,Qt::Key_Enter}){
            auto* hotkey=new QShortcut(QKeySequence(key),opener);
            hotkey->setContext(Qt::WidgetShortcut);
            hotkey->setAutoRepeat(false);
            QObject::connect(hotkey,&QShortcut::activated,opener,&Button::click);
        }
        nextInsert->setFixedHeight(InsertList::Row);
        root->addWidget(nextInsert);
        nextInsert->hide();
        filler=new QWidget(owner);
        root->addWidget(filler,1);
        filler->hide(); list->hide(); strip->hide();
    }
    void sizeList() {
        if (!session || !list || panelOnly) return;
        const int h=owner->height()-((list->activate || nextInsert->isHidden())?0:InsertList::Row);
        if (list->activate && page!=Page::Instrument) {
            // Give the chain priority. Use any spare space for this bus's
            // live scope, never a second copy of the plug-in controls.
            list->sync(&bus(),selection(),h-42);
            const bool scope=chainMonitor && h-42-list->height()>=chainMonitor->minimumHeight();
            if (chainMonitor) chainMonitor->setVisible(scope);
            if (content) content->hide();
            filler->setVisible(!scope);
            return;
        }
        if (chainMonitor) chainMonitor->hide();
        // Keep the append slot outside the scroll area so the next action
        // never vanishes below a long mastering chain.
        const auto editor=content?content->minimumSizeHint().height():0;
        const int limit=view.bus==Master ? 10 : 4;
        const int reserve=view.bus==Master ? std::max(302,editor) : 403;
        const int n=browsing ? h-42 : std::clamp(h-42-reserve,InsertList::Row,limit*InsertList::Row);
        list->sync(&bus(),selection(),n);
        const bool fit=!browsing || (content && h-40-list->height() >= editor+2);
        if (content) content->setVisible(fit);
        filler->setVisible(!fit);
    }
    void syncStrip() {
        if (panelOnly) return;
        if (!session) { strip->hide(); list->sync(nullptr,0,0); nextInsert->hide(); filler->hide(); return; }
        strip->show();
        if (!bus().count) browsing=false;
        instrumentTab->setVisible(!chainOnly());
        if (!chainOnly()) instrumentTab->light(instrument().enabled,page==Page::Instrument && !browsing);
        const auto count=QString::number(bus().count)+" / "+QString::number(MaxFx);
        expand->setEnabled(bus().count!=0);
        expand->setText((view.bus==Master && !list->activate?"Master inserts  ":"FX  ")+count+
                        (list->activate || bus().count==0?"":browsing?"   ▴":"   ▾"));
        expand->setAccessibleName(expand->text());
        expand->light(bus().count!=0,list->activate ? page!=Page::Instrument : browsing);
        addButton->setVisible(view.bus<Master && !instrument().midiPort);
        addButton->setEnabled(!bus().full());
        const bool append=!list->activate && view.bus>=Master && !bus().full();
        if(!list->activate)nextInsert->setVisible(append);
        if (append) {
            const auto number=QString("%1").arg(bus().count+1,2,10,QChar('0'));
            if (nextInsert->text()!=number) {
                nextInsert->setText(number);
                nextInsert->setAccessibleName("Add master effect in slot "+number);
                nextInsert->setToolTip(nextInsert->accessibleName());
            }
        }
        addButton->setToolTip(bus().full()?"Chain full (16). Remove or replace an effect.":"Add an effect at the end of this chain");
        sizeList();
    }
    void begin() { if (!before) before = song(); }
    void move() {
        refresh();
        if (preview && !previewTimer.isActive()) previewTimer.start();
    }
    void finish(bool apply) {
        if (!before) return;
        previewTimer.stop();
        auto old = std::move(*before);
        before.reset();
        if (apply && slotCapture && !panelOnly) {
            // Only a real edit gesture enters finish(). Ignore reorder,
            // deletion and creation, which must keep their normal history.
            const auto& prior=old.rack.bus[view.bus];
            for(int i=0;i<bus().count;++i){
                const auto& slot=bus().entries[i];
                auto* previous=prior.find(slot.id);
                if(!previous || slot.type()!=previous->type())continue;
                const bool toggle=slot.enabled()!=previous->enabled();
                if(!toggle && slot.mix==previous->mix)continue;
                auto action=slotCapture(view.bus,slot.id,toggle,toggle?int(!slot.enabled()):slot.mix);
                if(!action)continue;
                song()=std::move(old);refresh();
                if(preview)preview();
                action();return;
            }
        }
        if (!apply) song() = old;
        // The panel has a transient parameter draft, not a second Undo stack.
        const bool ok = apply && (panelOnly ? song()!=old : session->commit(old));
        refresh();
        if (ok) { if (changed) changed(); }
        else if (preview) preview();
    }
    Edits edits() {
        return {[this]{begin();},[this]{move();},[this]{finish(true);},[this]{finish(false);}};
    }
    template<class F> void change(F f) {
        begin(); f(); finish(true);
    }
    void factory() {
        auto font = SoundFont::parse(factoryBank());
        change([&]{ instrument() = {true,font,0,0}; });
    }
    void setPower() {
        if (page==Page::Instrument && instrument().midiPort) {
            change([&]{instrument().enabled=!instrument().enabled;});
            return;
        }
        if (page == Page::Instrument && !instrument().font && !instrument().kinu) { if(!hostCatalog)factory(); return; }
        if (page==Page::Instrument && instrument().enabled && !song().tracks[view.bus].sample.data &&
            song().tracks[view.bus].source(view.bus)==0) {
            for (auto& c : song().tracks[view.bus].clips)
                for (auto& n : c.notes) if (!n.slides.empty() || n.fine || n.pan) {
                    QMessageBox::information(owner,"Slide notes",
                        "The drum generator cannot play these slides or note settings. Reset them before bypassing the instrument.");
                    return;
                }
        }
        if (page==Page::Instrument) change([&]{instrument().enabled=!instrument().enabled;});
        else toggle(view.slotId);
    }
    void reset() {
        change([&]{
            if (page==Page::Instrument && instrument().midiPort) instrument().midiPort=1;
            else if (page==Page::Instrument) instrument().levelDb10=-60;
            else if (auto* s=current()) {
                const bool on=s->enabled();
                s->settings=describeFx(s->type())->make();
                s->power(on);
            }
        });
    }
    Button* button(QString name, Button::Style style, QString id, std::function<void()> click) {
        auto* b = new Button(name,style);
        b->setObjectName(id);
        QObject::connect(b,&Button::clicked,owner,[f=std::move(click)]{ f(); });
        return b;
    }
    Dial* dial(int& value, DialSpec spec, QString id) {
        auto* d = new Dial(value,std::move(spec),edits());
        d->setObjectName(id);
        dials.push_back(d);
        bindings.emplace_back([d]{ d->update(); });
        return d;
    }
    void binary(QHBoxLayout* layout, QString title, bool& value, QString id) {
        auto* b = button(title,Button::Switch,id,[this,&value]{change([&]{ value = !value; });});
        auto* pair = row(3);
        pair->addWidget(b,0,Qt::AlignCenter);
        pair->addWidget(caption(title,text),0,Qt::AlignCenter);
        if (page == Page::Delay) latches.push_back(pair);
        layout->addLayout(pair);
        bindings.emplace_back([b,&value]{ b->light(value); });
    }
    Plot* plot() {
        graph = new Plot(page,song(),view,edits());
        return graph;
    }
    void addDials(QHBoxLayout* knobs) {
        body->addLayout(knobs,2);
    }
    void refresh() {
        if (!session) return;
        auto& fx=bus();
        if ((selection() && !fx.find(selection())) || (chainOnly() && !selection()))
            selection()=fx.count ? fx.entries[fx.count-1].id : 0;
        const int index=fx.index(selection());
        const auto target=index<0 ? (chainOnly() ? Page::Empty : Page::Instrument)
                                 : Page(int(fx.entries[index].type()));
        // Any displaced parameter references must be rebound before use,
        // including after external undo/redo while an inspector is open.
        if (!rebuilding && (!content || view.slotId!=selection() || boundIndex!=index || page!=target ||
               (page==Page::Instrument && midiPage!=bool(instrument().midiPort)))) {
            rebuild();
            return;
        }
        syncStrip();
        if (!power) return;
        power->light(enabled());
        power->setToolTip(midiPage ? (enabled() ? "Stop sending MIDI notes" : "Send MIDI notes") :
                           (enabled() ? "Bypass device" : "Enable device"));
        status->setText(enabled() ? (view.slotId ? "#"+QString::number(view.slotId) : QString{}) : "Bypass");
        meter->levels = view.meters.bus[view.bus];
        meter->update();
        if (graph) graph->update();
        for (auto& sync : bindings) sync();
    }
    void fitControls(int width) {
        const auto direction = width < 410 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
        for (auto* pair : latches) pair->setDirection(direction);
        if (eqRow) eqRow->setDirection(direction);
    }
    void rebuild() {
        if (rebuilding) return;
        rebuilding = true;
        previewTimer.stop();
        bindings.clear();
        dials.clear();
        eqRow = nullptr;
        latches.clear();
        power=nullptr; graph=nullptr; meter=nullptr;
        view.trace={}; view.meters={};
        if (content) {
            for (auto* editor:content->findChildren<QAbstractSpinBox*>()) editor->blockSignals(true);
            root->removeWidget(content);
            content->hide();
            content->setParent(nullptr);
            content->deleteLater();
            content = nullptr;
        }
        if (!session) { syncStrip(); rebuilding=false; return; }
        auto& fx=bus();
        if ((selection() && !fx.find(selection())) || (chainOnly() && !selection()))
            selection()=fx.count ? fx.entries[fx.count-1].id : 0;
        view.slotId=selection();
        boundIndex=fx.index(view.slotId);
        page=current()?Page(int(current()->type())):(chainOnly()?Page::Empty:Page::Instrument);
        midiPage=page==Page::Instrument && instrument().midiPort;
        content = new QWidget(owner);
        auto* layout = new QVBoxLayout(content);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(0);
        if (page==Page::Empty || (list->activate && page!=Page::Instrument)) {
            // The vacant slot itself opens the shared catalogue. Do not
            // present a second, incompatible set of quick-add buttons.
            root->addWidget(content,1);
            syncStrip();
            rebuilding=false;
            return;
        }
        auto* header = new QWidget;
        header->setObjectName("rackHeader");
        header->setAttribute(Qt::WA_StyledBackground);
        auto* top = new QHBoxLayout(header);
        top->setContentsMargins(6,1,7,1);
        top->setSpacing(6);
        power = button("Enable device",Button::Power,"devicePower",[this]{setPower();});
        top->addWidget(power);
        auto* title=caption(current()?qstr(describeFx(current()->type())->name):"SoundFont",text,15);
        title->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
        top->addWidget(title);
        if(page==Page::Instrument)bindings.emplace_back([this,title]{
            title->setText(instrument().midiPort?"MIDI Out":instrument().kinu?"Kinu":instrument().font?"SoundFont":"Instrument");
        });
        status = caption("",busColors[view.bus],12);
        if (view.bus==Master && QGuiApplication::palette().window().color().lightness()<120)
            status->setStyleSheet("color:palette(highlight)");
        top->addWidget(status);
        top->addStretch();
        meter = new MiniMeter;
        top->addWidget(meter,4);
        meter->setVisible(!midiPage);
        top->addWidget(button(midiPage?"Reset MIDI port":page == Page::Instrument ? "Reset instrument level" : "Reset device",
                              Button::Reset,"deviceReset",[this]{reset();}));
        layout->addWidget(header);
        body = new QVBoxLayout;
        body->setContentsMargins(11,10,11,9);
        body->setSpacing(8);
        layout->addLayout(body,1);
        switch (page) {
        case Page::Empty: break;
        case Page::Instrument: makeInstrument(); break;
        case Page::Eq: makeEq(); break;
        case Page::Delay: makeDelay(); break;
        case Page::Room: makeRoom(); break;
        case Page::Utility: makeUtility(); break;
        case Page::Dynamics: makeDynamics(); break;
        case Page::Limiter: makeLimiter(); break;
        case Page::Neptunia: makeVoice(); break;
        }
        fitControls(owner->width());
        root->addWidget(content,1);
        refresh();
        rebuilding = false;
    }
    void makeInstrument();
    void makeVoice();
    QSpinBox* portField(bool sender) {
        auto* spin=new QSpinBox;
        spin->setObjectName(sender?"midiOutPort":"voiceMixerPort");
        spin->setAccessibleName(sender?"MIDI Out port":"Neptunia MIDI input port");
        spin->setToolTip("Internal MIDI port. Match the same number on both devices.");
        spin->setRange(1,MaxMidiPort);spin->setMinimumSize(86,36);
        spin->setKeyboardTracking(false);spin->setAlignment(Qt::AlignCenter);
        spin->setFont(type(15,QFont::DemiBold));
        // Re-resolve by bus and stable id. A delayed focus-out after an
        // undo must never write to a replacement or to another track.
        const int channel=view.bus,id=view.slotId;
        auto get=[this,sender,channel,id]() -> int* {
            if(view.bus!=channel || view.slotId!=id)return nullptr;
            if(sender)return channel<Master && instrument().midiPort ? &instrument().midiPort : nullptr;
            auto* slot=bus().find(id);
            if(!slot || slot->type()!=Fx::Neptunia)return nullptr;
            return &std::get<Neptunia>(slot->settings).port;
        };
        bindings.emplace_back([spin,get]{
            if(auto* value=get();value && spin->value()!=*value){
                QSignalBlocker block(spin);
                spin->setValue(*value);
            }
        });
        QObject::connect(spin,&QSpinBox::valueChanged,owner,[this,get](int port) {
            if(auto* field=get();field && *field!=port)
                change([&]{*field=port;});
        });
        return spin;
    }
    void makeEq();
    void makeDelay();
    void makeUtility();
    void makeRoom();
    void makeDynamics();
    void makeLimiter();
};

void DeviceRack::Private::makeVoice(){
    body->setContentsMargins(10,5,10,5);
    body->setSpacing(4);
    auto& p=bus().get<Neptunia>(view.slotId);
    auto* route=row();
    route->addWidget(caption("MIDI In",text));
    route->addWidget(portField(false));
    route->addStretch();
    body->addLayout(route);
    auto* controls=row();
    controls->addWidget(dial(p.transposeCents,{"Transpose",-1200,1200,0,100," st",false,{},10},"voiceTranspose"));
    controls->addWidget(dial(p.formantCents,{"Formant",-1200,1200,0,100," st",false,{},10},"voiceFormant"));
    controls->addWidget(dial(p.correction,percent("Correction",100),"voiceCorrection"));
    addDials(controls);
    auto* second=row();
    second->addWidget(dial(p.speedMs,{"Speed",0,500,35,1," ms"},"voiceSpeed"),1);
    second->addWidget(dial(p.glideMs,{"Glide",0,500,25,1," ms"},"voiceGlide"),1);
    addDials(second);
    auto* key=row(6);
    binary(key,"Auto",p.chromatic,"voiceChromatic");
    const int channel=view.bus,id=view.slotId;
    auto option=[this,key,channel,id](const QString& name,const QString& label,
                                      const QStringList& items,int Neptunia::*field,int stretch){
        auto* combo=selector(name);
        combo->setAccessibleName(label);
        combo->addItems(items);
        combo->setToolTip(label+" for Auto correction. A held MIDI note overrides the scale.");
        key->addWidget(combo,stretch);
        // A popup can outlive a slot removal, Undo or bus change.
        auto get=[this,channel,id,field]() -> int* {
            if(view.bus!=channel || view.slotId!=id)return nullptr;
            auto* slot=bus().find(id);
            if(!slot || slot->type()!=Fx::Neptunia)return nullptr;
            return &(std::get<Neptunia>(slot->settings).*field);
        };
        bindings.emplace_back([combo,get]{
            if(auto* value=get();value && combo->currentIndex()!=*value){
                QSignalBlocker block(combo);
                combo->setCurrentIndex(*value);
            }
        });
        QObject::connect(combo,&QComboBox::currentIndexChanged,owner,[this,get](int value){
            if(auto* target=get();value>=0 && target && *target!=value)
                change([&]{*target=value;});
        });
    };
    option("voiceMixerTonic","Tonic",{"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"},
           &Neptunia::tonic,1);
    option("voiceMixerScale","Scale",{"Chromatic","Major","Natural Minor","Harmonic Minor"},
           &Neptunia::scale,3);
    body->addLayout(key);
}

void DeviceRack::Private::makeInstrument() {
    auto& inst = instrument();
    if(inst.midiPort){
        auto* route=row();
        route->addWidget(caption("Port",text,14));
        route->addWidget(portField(true));
        route->addStretch();
        if(hostCatalog){
            auto* choose=button("Replace…",Button::Key,"addInstrument",[this]{hostCatalog(false,view.bus,0,false);});
            choose->setMinimumSize(108,36);route->addWidget(choose);
        }
        body->addLayout(route);
        auto* destinations=caption("",muted,13);
        destinations->setObjectName("midiDestinations");
        destinations->setWordWrap(true);
        body->addWidget(destinations);
        bindings.emplace_back([this,destinations,&inst]{
            QStringList names;
            for(int t=0;t<BusCount;++t){
                const auto& chain=song().rack.bus[t];
                for(int i=0;i<chain.count;++i){
                    const auto* voice=std::get_if<Neptunia>(&chain.entries[i].settings);
                    if(!voice || !voice->enabled || voice->port!=inst.midiPort ||
                       (t<Master && (!song().tracks[t].active || song().rack.instruments[t].midiPort)))continue;
                    const auto title=t==Master?QString("Master"):
                        QString::fromStdString(t>Master?song().rack.routing.groups[t-FirstBus].name:song().tracks[t].name);
                    names<<QString("%1 · Neptunia %2").arg(title.isEmpty()?QString("Track %1").arg(t+1):title).arg(i+1);
                }
            }
            const auto body=!inst.enabled?QString("MIDI Out is off."):
                names.isEmpty()?QString("No receiver on this port. Add Neptunia to the audio track and match its MIDI In port."):
                names.join("   /   ");
            const auto value=QFontMetrics(destinations->font()).elidedText(body,Qt::ElideRight,
                            std::max(460,2*destinations->width()));
            destinations->setText(value);destinations->setToolTip(body.toHtmlEscaped());
        });
        body->addStretch();
        return;
    }
    auto* files = row();
    auto* bankName = caption("",text,14);
    bankName->setMinimumWidth(55);
    bankName->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    files->addWidget(bankName,1);
    if(hostCatalog){
        auto* choose=button("+ Instrument",Button::Key,"addInstrument",[this]{hostCatalog(false,view.bus,0,false);});
        choose->setToolTip("Choose an instrument or sample");choose->setFixedWidth(116);
        files->addWidget(choose);
    }else{
        auto* factoryKey = button("Factory",Button::Key,"loadFactory",[this]{factory();});
        factoryKey->setToolTip("Use the original Thread Studies bank");
        factoryKey->setFixedWidth(78);
        files->addWidget(factoryKey);
    }
    auto* edit=button("Edit Kinu",Button::Key,"editKinu",[this]{
        if(editKinu)editKinu(view.bus);
    });
    edit->setFixedWidth(92);files->addWidget(edit);
    auto* open=button("Open SoundFont",Button::Open,"openSoundFont",[this] {
        auto path = QFileDialog::getOpenFileName(owner,"Load SoundFont",{},"SoundFont 2 (*.sf2 *.SF2)");
        if (path.isEmpty()) return;
        try {
            auto font = SoundFont::load(nativePath(path));
            const auto& patch = font->presets().front();
            change([&]{ instrument() = {true,font,patch.bank,patch.program}; });
        } catch (const std::exception& e) {
            QMessageBox::warning(owner,"Cannot load SoundFont",QString::fromUtf8(e.what()));
        }
    });
    files->addWidget(open);
    bindings.emplace_back([this,edit,open,&inst]{
        const bool active=inst.kinu && bool(editKinu);
        edit->setVisible(active);
        open->setVisible(!active);
    });
    body->addLayout(files);
    auto* pick = row();
    auto* patches = selector("preset");
    auto* previous = button("Previous preset",Button::ArrowLeft,"previousPreset",[patches] {
        const int count = patches->count();
        if (count) patches->setCurrentIndex((patches->currentIndex()+count-1)%count);
    });
    pick->addWidget(previous);
    pick->addWidget(patches,1);
    auto* next = button("Next preset",Button::ArrowRight,"nextPreset",[patches] {
        const int count = patches->count();
        if (count) patches->setCurrentIndex((patches->currentIndex()+1)%count);
    });
    pick->addWidget(next);
    bindings.emplace_back([previous,next,&inst] {
        const bool multiple = inst.kinu || (inst.font && inst.font->presets().size()>1);
        previous->setEnabled(multiple);
        next->setEnabled(multiple);
    });
    QObject::connect(patches,&QComboBox::currentIndexChanged,owner,[this,&inst](int i) {
        if(inst.kinu){
            if(i>=0&&size_t(i)<KinuPresets.size())change([&]{inst.kinu=KinuPresets[i].patch;});
            return;
        }
        if (!inst.font || i < 0 || size_t(i) >= inst.font->presets().size()) return;
        const auto& p = inst.font->presets()[i];
        change([&]{ inst.bank = p.bank; inst.program = p.program; });
    });
    body->addLayout(pick);
    body->addWidget(plot(),3);
    auto* keysRow = row();
    auto* volume = dial(inst.levelDb10,gain("Level",-600,60,-60),"sfLevel");
    volume->setMaximumWidth(140);
    keysRow->addWidget(volume,2);
    auto* notes = new QGridLayout;
    notes->setHorizontalSpacing(4); notes->setVerticalSpacing(4);
    constexpr int pitches[]{48,55,60,64,67,69,72,76};
    const QStringList names{"C3","G3","C4","E4","G4","A4","C5","E5"};
    for (int i=0; i<8; ++i) {
        const int pitch = pitches[i];
        auto* key = button(names[i],Button::Key,"audition"+QString::number(pitch),[this,pitch] {
            if (hit) hit(view.bus,pitch,100);
        });
        key->setToolTip("Audition "+names[i]);
        key->setMinimumHeight(42);
        notes->addWidget(key,i/4,i%4);
        bindings.emplace_back([this,key]{key->setEnabled(bool(hit));});
    }
    keysRow->addLayout(notes,4);
    body->addLayout(keysRow,2);
    bindings.emplace_back([bankName,patches,volume,&inst,cache=std::string{}]() mutable {
        const auto& f = inst.font;
        const QSignalBlocker guard(patches);
        volume->setEnabled(bool(f)||inst.kinu.has_value());
        patches->setEnabled(bool(f)||inst.kinu.has_value());
        if(inst.kinu){
            bankName->setText("Wavetable");
            if(cache!="Kinu"){
                patches->clear();cache="Kinu";
                for(auto& tone:KinuPresets)patches->addItem(qstr(tone.name));
            }
            patches->setPlaceholderText("Edited sound");
            int index=-1;
            for(int i=0;i<int(KinuPresets.size());++i)if(KinuPresets[i].patch==*inst.kinu)index=i;
            patches->setCurrentIndex(index);return;
        }
        if (!f) {
            bankName->setText("Native source");
            cache.clear();
            patches->clear();
            patches->setPlaceholderText("No bank loaded");
            return;
        }
        bankName->setText(QString::fromStdString(f->name()));
        if (f->digest() != cache) {
            patches->clear();
            for (const auto& p : f->presets()) {
                auto title = QString("%1 : %2    %3").arg(p.bank,3,10,QChar('0')).arg(p.program,3,10,QChar('0'))
                                                .arg(QString::fromStdString(p.name));
                patches->addItem(title);
            }
            cache = f->digest();
        }
        auto* ptr = f->find(inst.bank,inst.program);
        if (ptr) patches->setCurrentIndex(int(ptr-f->presets().data()));
    });
}

void DeviceRack::Private::makeEq() {
    auto& eq = bus().get<Equalizer>(view.slotId);
    auto* graphWidget = plot();
    body->addWidget(graphWidget,3);
    auto* bands = row(3);
    auto* select = selector("filterType");
    select->setMinimumWidth(103);
    auto* decks = new QStackedWidget;
    decks->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    for (int i=0; i<7; ++i) {
        auto* b = button(QString::number(i+1),Button::Key,"band"+QString::number(i+1),
                         [this,i]{view.band = i; refresh();});
        b->setMinimumHeight(38);
        b->setToolTip("Band "+QString::number(i+1));
        bands->addWidget(b,1);
        bindings.emplace_back([this,b,i]{ b->light(false,i==view.band); });
        auto& band = eq.bands[i];
        auto* deck = new QWidget;
        auto* knobs = row();
        deck->setLayout(knobs);
        auto* hz = dial(band.hz,{"Frequency",20,20000,Equalizer{}.bands[i].hz,1," Hz",true,frequency,10},
                        "eqHz"+QString::number(i+1));
        auto* level = dial(band.gainDb10,gain("Gain",-180,180),"eqGain"+QString::number(i+1));
        auto* q = dial(band.q100,{"Q",10,1200,71,100,"",true,{},5},"eqQ"+QString::number(i+1));
        knobs->addWidget(hz); knobs->addWidget(level); knobs->addWidget(q);
        bindings.emplace_back([&band,hz,level,q] {
            hz->setEnabled(band.type != Filter::Off);
            level->setEnabled(band.hasGain());
            q->setEnabled(band.type != Filter::Off);
        });
        decks->addWidget(deck);
    }
    for (const auto& s : filterNames) select->addItem(s);
    eqRow = row(4);
    eqRow->addLayout(bands,7);
    eqRow->addWidget(select,3);
    body->addLayout(eqRow);
    body->addWidget(decks,2);
    graphWidget->selectBand = [this](int i){ view.band=i; refresh(); };
    QObject::connect(select,&QComboBox::currentIndexChanged,owner,[this,&eq](int i) {
        if (i >= 0) change([&]{ eq.bands[view.band].type = Filter(i); });
    });
    bindings.emplace_back([this,&eq,decks,select] {
        QSignalBlocker guard(select);
        decks->setCurrentIndex(view.band);
        select->setCurrentIndex(int(eq.bands[view.band].type));
    });
}

void DeviceRack::Private::makeDelay() {
    auto& d = bus().get<Delay>(view.slotId);
    body->addWidget(plot(),3);
    auto* mode = row(5);
    binary(mode,"Sync",d.sync,"delaySync");
    mode->addStretch();
    auto* times = selector("noteDivision");
    times->setMinimumWidth(98);
    times->setMaximumWidth(185);
    for (int ticks : gridTimes) times->addItem(division(ticks),ticks);
    mode->addWidget(times,3);
    mode->addStretch();
    binary(mode,"Ping-pong",d.pingPong,"pingPong");
    body->addLayout(mode);
    auto* knobs = row();
    auto* ms = dial(d.ms,{"Time",1,2000,375,1," ms",true,{},5},"delayTime");
    knobs->addWidget(ms);
    knobs->addWidget(dial(d.feedback,percent("Feedback",Delay{}.feedback,95),"feedback"));
    knobs->addWidget(dial(d.dry,percent("Dry",Delay{}.dry),"dry"));
    knobs->addWidget(dial(d.wet,percent("Wet",Delay{}.wet),"wet"));
    addDials(knobs);
    QObject::connect(times,&QComboBox::currentIndexChanged,owner,[this,times,&d](int index) {
        if (index >= 0) change([&]{ d.ticks = times->itemData(index).toInt(); });
    });
    bindings.emplace_back([times,ms,&d]{
        QSignalBlocker guard(times);
        times->setVisible(d.sync);
        ms->setVisible(!d.sync);
        auto index = times->findData(d.ticks);
        if (index < 0) {
            index = times->count();
            times->addItem(division(d.ticks),d.ticks);
        }
        times->setCurrentIndex(index);
    });
}
void DeviceRack::Private::makeRoom() {
    auto& r = bus().get<Reverb>(view.slotId);
    body->addWidget(plot(),3);
    auto* knobs = row();
    knobs->addWidget(dial(r.preMs,{"Pre-delay",0,150,12,1," ms"},"preDelay"));
    knobs->addWidget(dial(r.decayMs,{"Decay",150,8000,1350,1," ms",true,
        [](int x){return QString::number(x*.001,'f',2)+" s";},50},"decay"));
    knobs->addWidget(dial(r.damping,percent("Damping",58),"damping"));
    knobs->addWidget(dial(r.mix,percent("Mix",16),"roomMix"));
    addDials(knobs);
}
void DeviceRack::Private::makeUtility() {
    auto& u = bus().get<Utility>(view.slotId);
    body->addWidget(plot(),3);
    auto* mode = row();
    mode->addStretch();
    binary(mode,"Mono",u.mono,"mono");
    mode->addStretch();
    body->addLayout(mode);
    auto* knobs = row();
    knobs->addWidget(dial(u.gainDb10,gain("Trim",-600,120),"trim"));
    knobs->addWidget(dial(u.balance,{"Balance",-100,100,0,1,"",false,[](int n) {
        return !n ? QString("Center") : QString::number(std::abs(n)) + (n<0 ? " L" : " R");
    }},"balance"));
    auto* width = dial(u.width,percent("Width",100,200),"width");
    knobs->addWidget(width);
    bindings.emplace_back([width,&u]{ width->setEnabled(!u.mono); });
    addDials(knobs);
}
void DeviceRack::Private::makeDynamics() {
    auto& c = bus().get<Compressor>(view.slotId);
    body->addWidget(plot(),3);
    auto* upper = row();
    upper->addWidget(dial(c.thresholdDb10,gain("Threshold",-600,0,-180),"threshold"));
    upper->addWidget(dial(c.ratio10,{"Ratio",10,200,30,10,":1",true},"ratio"));
    upper->addWidget(dial(c.kneeDb10,gain("Knee",0,240,60),"knee"));
    addDials(upper);
    auto* lower = row();
    lower->addWidget(dial(c.attackMs10,{"Attack",1,2000,100,10," ms",true},"attack"));
    lower->addWidget(dial(c.releaseMs,{"Release",5,2000,120,1," ms",true,{},5},"release"));
    lower->addWidget(dial(c.makeupDb10,gain("Makeup",-120,180),"makeup"));
    addDials(lower);
}
void DeviceRack::Private::makeLimiter() {
    auto& limit = bus().get<Limiter>(view.slotId);
    body->addWidget(plot(),3);
    auto* knobs = row();
    knobs->addWidget(dial(limit.inputDb10,gain("Input",-180,180),"limitInput"));
    knobs->addWidget(dial(limit.ceilingDb10,gain("Ceiling",-240,0,-10),"ceiling"));
    knobs->addWidget(dial(limit.releaseMs,{"Release",5,2000,100,1," ms",true,{},5},"limitRelease"));
    addDials(knobs);
}

DeviceRack::DeviceRack(QWidget* parent) : QWidget(parent) {
    static const bool registered = []{rackResources();return true;}();
    (void)registered;
    d = std::make_unique<Private>(this);
}
DeviceRack::~DeviceRack() = default;
void DeviceRack::setSession(History* history, std::function<void()> changed) {
    d->finish(false);
    d->session = history;
    d->selected={};
    d->browsing=false;
    d->changed = std::move(changed);
    d->rebuild();
}
void DeviceRack::addHeaderControl(QWidget* control) {
    d->strip->layout()->addWidget(control);
}
void DeviceRack::setSlotMenu(std::function<bool(int,int,bool,QPoint,std::function<void()>)> open){
    d->list->automation=[this,open=std::move(open)](int id,bool power,QPoint at,std::function<void()> exact){
        return open && open(d->view.bus,id,power,at,std::move(exact));
    };
}
void DeviceRack::setSlotCapture(std::function<std::function<void()>(int,int,bool,int)> capture){
    d->slotCapture=std::move(capture);
}
void DeviceRack::setInstalledEffects(InstalledEffects populate){d->installed=std::move(populate);}
void DeviceRack::setTouchRows(bool touch){d->list->touchRows(touch);}
void DeviceRack::setInsertOpener(std::function<void(int,int)> open) {
    d->list->activate=[this,open=std::move(open)](int id){
        const int bus=d->view.bus;
        d->choose(id);
        if(open)open(bus,id);
    };
    d->root->removeWidget(d->nextInsert);
    d->list->showVacancies(d->nextInsert,[this](int pos,QPoint at){d->catalog(at,0,false,pos);});
    d->list->moveToRow=[this](int id,int pos){
        d->change([&]{if(d->bus().moveToRow(id,pos))d->selection()=id;});
        d->list->reveal(id);
    };
    d->addButton->setText("+ Add FX");
    d->addButton->setAccessibleName("Add effect");
    d->addButton->setFixedWidth(112);
    d->expand->setToolTip("Focus effect slots  ·  Up / Down to select, Enter to edit");
    if(d->session)d->rebuild();
}
void DeviceRack::bindPanel(History& draft,int bus,int id,std::function<void()> changed) {
    d->panelOnly=true;
    d->view.bus=bus;
    d->selection()=id;
    d->session=&draft;
    d->changed=std::move(changed);
    d->strip->hide();
    d->strip->setEnabled(false);
    d->list->hide();
    d->nextInsert->hide();
    d->filler->hide();
    setMinimumSize(360,340);
    d->rebuild();
}
void DeviceRack::setChainMonitor(QWidget* view) {
    if (view==d->chainMonitor) return;
    if (d->chainMonitor) {
        d->root->removeWidget(d->chainMonitor);
        d->chainMonitor->hide();
        d->chainMonitor->deleteLater();
    }
    d->chainMonitor=view;
    if (view) d->root->addWidget(view,1);
    d->syncStrip();
}
bool DeviceRack::editing() const {return d->before.has_value();}
bool DeviceRack::cancelGesture() {
    // The host may already be processing its Escape shortcut. Dispatching
    // another key event here would re-enter that shortcut indefinitely.
    if (d->list->cancelGesture()) return true;
    if (!d->before) return false;
    if (d->graph && d->graph->cancelGesture()) return true;
    for (auto* dial:d->dials) if (dial->cancelGesture()) return true;
    d->finish(false);
    return true;
}
void DeviceRack::setSynthEditor(std::function<void(int)> edit) {
    d->editKinu=std::move(edit);refresh();
}
void DeviceRack::setCatalog(std::function<void(bool,int,int,bool)> open) {
    d->hostCatalog=std::move(open);
    if(d->session)d->rebuild();
}
void DeviceRack::setPreview(std::function<void()> preview) { d->preview = std::move(preview); }
void DeviceRack::setAudition(std::function<void(int,int,int)> hit) {
    d->hit = std::move(hit);
    refresh();
}
void DeviceRack::selectBus(int bus) {
    if (bus < 0 || bus >= BusCount || d->view.bus == bus) return;
    d->finish(true);
    d->view.bus = bus;
    d->view.trace = {};
    d->browsing=false;
    d->rebuild();
}
void DeviceRack::showDevice(Page page) {
    if (!d->session) return;
    if (page==Page::Instrument) d->choose(0);
    else if (const int id=d->bus().first(Fx(int(page)))) d->choose(id);
}
bool DeviceRack::selectInsert(int id) {
    if (!d->session || !d->bus().find(id)) return false;
    d->choose(id);
    return true;
}
int DeviceRack::selectedInsert() const noexcept { return d->view.slotId; }
void DeviceRack::setMeters(const Meters& meters) {
    auto& v=d->view;
    v.meters=meters;
    auto& level=v.meters.bus[v.bus];
    if (v.slotId) {
        const auto* fx=level.find(v.slotId);
        level.left=fx?fx->left:0.f;
        level.right=fx?fx->right:0.f;
        level.reductionDb=level.limitDb=fx?fx->reductionDb:0.f;
    }
    v.trace[v.cursor]=level;
    v.cursor=(v.cursor+1)%v.trace.size();
    if (d->meter) {
        d->meter->levels=level;
        d->meter->update();
    }
    if (d->graph && (d->page==Page::Dynamics || d->page==Page::Limiter || d->page==Page::Utility))
        d->graph->update();
}
void DeviceRack::setSampleRate(int rate) {
    d->view.rate = std::clamp(rate,8000,192000);
    refresh();
}
void DeviceRack::setPlayhead(int tick) {
    d->view.tick = std::clamp(tick,0,MaxSongTicks);
    if (d->graph && d->page == Page::Delay) d->graph->update();
}
void DeviceRack::refresh() { d->refresh(); }
int DeviceRack::selectedBus() const noexcept { return d->view.bus; }
Page DeviceRack::selectedPage() const noexcept { return d->page; }
void DeviceRack::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    d->fitControls(width());
    d->sizeList();
}
} // namespace ayaori::devices
