// SPDX-License-Identifier: GPL-3.0-only
#include "device_rack.hpp"
#include "graphs.hpp"
#include "../factory_bank.hpp"
#include <QComboBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <optional>

// Force registration from the static resource library.
static void rackResources() { Q_INIT_RESOURCE(controls); }

namespace ayaori::devices {
using namespace ui;
namespace {
const std::array<QString,7> tabs{"Instrument","Utility","EQ","Delay","Room","Dynamics","Limiter"};
const std::array<QString,7> titles{"SoundFont","Stereo utility","Parametric EQ","Stereo delay",
                                    "Room reverb","Compressor","Peak limiter"};
const std::array<QString,7> keys{"instrument","utility","eq","delay","room","dynamics","limiter"};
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
    View view;
    Page page = Page::Instrument;
    std::optional<Song> before;
    QVBoxLayout* root;
    QWidget* content{};
    QGridLayout* tabRow{};
    QBoxLayout* eqRow{};
    std::vector<QBoxLayout*> latches;
    std::array<Button*,7> tab{};
    Button* power{};
    QLabel* status{};
    MiniMeter* meter{};
    Plot* graph{};
    QVBoxLayout* body{};
    std::vector<std::function<void()>> bindings;
    QTimer previewTimer;
    bool compact{}, rebuilding{};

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
        owner->setStyleSheet(
            "#deviceRack { background:#24282e; color:#eef0f3; }"
            "#rackHeader { background:#2b3037; border-bottom:1px solid #13161a; }"
            "#deviceRack QComboBox, #deviceRack QDoubleSpinBox { background:#191c20; color:#eef0f3;"
            "border:1px solid #101317; border-radius:3px; padding:2px 6px; selection-background-color:#75522e; }"
            "#deviceRack QComboBox:focus, #deviceRack QDoubleSpinBox:focus { border-color:#ffb85a; }"
            "#deviceRack QComboBox:disabled { color:#77818c; }"
            "#deviceRack QComboBox QAbstractItemView { background:#191c20; color:#eef0f3;"
            "selection-background-color:#53402b; selection-color:#ffce84; }");
    }
    Song& song() const { return session->song; }
    Bus& bus() const { return song().rack.bus[view.bus]; }
    Instrument& instrument() const { return song().rack.instruments[view.bus]; }
    bool available(Page pg) const {
        return view.bus == Master ? pg != Page::Instrument : pg != Page::Limiter;
    }
    bool& enabled(Page pg) const {
        switch (pg) {
        case Page::Instrument: return instrument().enabled;
        case Page::Utility: return bus().utility.enabled;
        case Page::Eq: return bus().equalizer.enabled;
        case Page::Delay: return bus().delay.enabled;
        case Page::Room: return bus().reverb.enabled;
        case Page::Dynamics: return bus().compressor.enabled;
        case Page::Limiter: return song().rack.limiter.enabled;
        }
        return song().rack.limiter.enabled;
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
        if (!apply) song() = old;
        const bool ok = apply && session->commit(old);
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
        if (page == Page::Instrument && !instrument().font) { factory(); return; }
        if (page == Page::Instrument && view.bus == 0 && instrument().enabled) {
            for (auto& c : song().tracks[0].clips)
                for (auto& n : c.notes) if (!n.slides.empty() || n.fine || n.pan) {
                    QMessageBox::information(owner,"Slide notes",
                        "The drum generator cannot play these slides or note settings. Reset them before bypassing SoundFont.");
                    return;
                }
        }
        change([&]{ enabled(page) = !enabled(page); });
    }
    void reset() {
        change([&]{
            switch (page) {
            case Page::Instrument: instrument().levelDb10 = -60; break;
            case Page::Utility: bus().utility = {enabled(page)}; break;
            case Page::Eq: bus().equalizer = {enabled(page)}; break;
            case Page::Delay: bus().delay = {enabled(page)}; break;
            case Page::Room: bus().reverb = {enabled(page)}; break;
            case Page::Dynamics: bus().compressor = {enabled(page)}; break;
            case Page::Limiter: song().rack.limiter = {enabled(page)}; break;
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
        if (!session || !power) return;
        for (int i=0; i<7; ++i)
            if (tab[i]) tab[i]->light(enabled(Page(i)),i == int(page));
        power->light(enabled(page));
        power->setToolTip(enabled(page) ? "Bypass device" : "Enable device");
        status->setText(enabled(page) ? busNames[view.bus] : "Bypass");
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
    void layoutTabs() {
        if (!tabRow) return;
        const int columns = compact ? 3 : 6;
        int n=0;
        for (auto* b : tab) if (b) {
            tabRow->addWidget(b,n/columns,n%columns);
            ++n;
        }
    }
    void rebuild() {
        if (rebuilding) return;
        rebuilding = true;
        previewTimer.stop();
        bindings.clear();
        eqRow = nullptr;
        latches.clear();
        tab.fill(nullptr);
        power = nullptr; tabRow = nullptr; graph = nullptr; meter = nullptr;
        if (content) {
            root->removeWidget(content);
            content->hide();
            content->setParent(nullptr);
            content->deleteLater();
            content = nullptr;
        }
        if (!session) { rebuilding = false; return; }
        content = new QWidget(owner);
        auto* layout = new QVBoxLayout(content);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(0);
        tabRow = new QGridLayout;
        tabRow->setSpacing(0);
        tabRow->setContentsMargins(0,0,0,0);
        for (int i=0; i<7; ++i) if (available(Page(i))) {
            tab[i] = button(tabs[i],Button::Tab,"tab_"+keys[i],[this,i]{owner->showDevice(Page(i));});
        }
        layoutTabs();
        layout->addLayout(tabRow);
        auto* header = new QWidget;
        header->setObjectName("rackHeader");
        header->setAttribute(Qt::WA_StyledBackground);
        auto* top = new QHBoxLayout(header);
        top->setContentsMargins(6,1,7,1);
        top->setSpacing(6);
        power = button("Enable device",Button::Power,"devicePower",[this]{setPower();});
        top->addWidget(power);
        top->addWidget(caption(titles[int(page)],text,15));
        status = caption("",busColors[view.bus],12);
        top->addWidget(status);
        top->addStretch();
        meter = new MiniMeter;
        top->addWidget(meter,4);
        top->addWidget(button(page == Page::Instrument ? "Reset instrument level" : "Reset device",
                              Button::Reset,"deviceReset",[this]{reset();}));
        layout->addWidget(header);
        body = new QVBoxLayout;
        body->setContentsMargins(11,10,11,9);
        body->setSpacing(8);
        layout->addLayout(body,1);
        switch (page) {
        case Page::Instrument: makeInstrument(); break;
        case Page::Eq: makeEq(); break;
        case Page::Delay: makeDelay(); break;
        case Page::Room: makeRoom(); break;
        case Page::Utility: makeUtility(); break;
        case Page::Dynamics: makeDynamics(); break;
        case Page::Limiter: makeLimiter(); break;
        }
        fitControls(owner->width());
        root->addWidget(content);
        content->show();
        refresh();
        rebuilding = false;
    }
    void makeInstrument();
    void makeEq();
    void makeDelay();
    void makeUtility();
    void makeRoom();
    void makeDynamics();
    void makeLimiter();
};

void DeviceRack::Private::makeInstrument() {
    auto& inst = instrument();
    auto* files = row();
    auto* bankName = caption("",text,14);
    bankName->setMinimumWidth(55);
    bankName->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    files->addWidget(bankName,1);
    auto* factoryKey = button("Factory",Button::Key,"loadFactory",[this]{factory();});
    factoryKey->setToolTip("Use the original Thread Studies bank");
    factoryKey->setFixedWidth(78);
    files->addWidget(factoryKey);
    files->addWidget(button("Open SoundFont",Button::Open,"openSoundFont",[this] {
        auto path = QFileDialog::getOpenFileName(owner,"Load SoundFont",{},"SoundFont 2 (*.sf2 *.SF2)");
        if (path.isEmpty()) return;
        try {
            auto font = SoundFont::load(nativePath(path));
            const auto& patch = font->presets().front();
            change([&]{ instrument() = {true,font,patch.bank,patch.program}; });
        } catch (const std::exception& e) {
            QMessageBox::warning(owner,"Cannot load SoundFont",QString::fromUtf8(e.what()));
        }
    }));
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
        const bool multiple = inst.font && inst.font->presets().size()>1;
        previous->setEnabled(multiple);
        next->setEnabled(multiple);
    });
    QObject::connect(patches,&QComboBox::currentIndexChanged,owner,[this,&inst](int i) {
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
        volume->setEnabled(bool(f));
        patches->setEnabled(bool(f));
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
    auto& eq = bus().equalizer;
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
    auto& d = bus().delay;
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
    knobs->addWidget(dial(d.feedback,percent("Feedback",28,95),"feedback"));
    knobs->addWidget(dial(d.dry,percent("Dry",100),"dry"));
    knobs->addWidget(dial(d.wet,percent("Wet",24),"wet"));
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
    auto& r = bus().reverb;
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
    auto& u = bus().utility;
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
    auto& c = bus().compressor;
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
    auto& limit = song().rack.limiter;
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
    d->changed = std::move(changed);
    d->rebuild();
}
void DeviceRack::setPreview(std::function<void()> preview) { d->preview = std::move(preview); }
void DeviceRack::setAudition(std::function<void(int,int,int)> hit) {
    d->hit = std::move(hit);
    refresh();
}
void DeviceRack::selectBus(int bus) {
    if (bus < 0 || bus > Master || d->view.bus == bus) return;
    d->finish(true);
    d->view.bus = bus;
    d->view.trace = {};
    if (!d->available(d->page)) d->page = bus == Master ? Page::Limiter : Page::Instrument;
    d->rebuild();
}
void DeviceRack::showDevice(Page page) {
    if (!d->available(page) || d->page == page) return;
    d->finish(true);
    d->page = page;
    d->rebuild();
}
void DeviceRack::setMeters(const Meters& meters) {
    auto& v = d->view;
    v.meters = meters;
    v.trace[v.cursor] = meters.bus[v.bus];
    v.cursor = (v.cursor+1)%v.trace.size();
    if (d->meter) {
        d->meter->levels = meters.bus[v.bus];
        d->meter->update();
    }
    if (d->graph && (d->page == Page::Dynamics || d->page == Page::Limiter || d->page == Page::Utility))
        d->graph->update();
}
void DeviceRack::setSampleRate(int rate) {
    d->view.rate = std::clamp(rate,8000,192000);
    refresh();
}
void DeviceRack::setPlayhead(int tick) {
    d->view.tick = std::clamp(tick,0,SongTicks);
    if (d->graph && d->page == Page::Delay) d->graph->update();
}
void DeviceRack::refresh() { d->refresh(); }
int DeviceRack::selectedBus() const noexcept { return d->view.bus; }
Page DeviceRack::selectedPage() const noexcept { return d->page; }
void DeviceRack::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    d->fitControls(width());
    const bool narrow = width() < 474;
    if (narrow != d->compact) {
        d->compact = narrow;
        d->layoutTabs();
    }
}
} // namespace ayaori::devices
