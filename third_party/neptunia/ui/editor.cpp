// SPDX-License-Identifier: AGPL-3.0-only
#include "editor.hpp"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QComboBox>
#include <QAbstractItemView>
#include <QDial>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTouchEvent>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <cmath>

namespace neptunia {
namespace {
const QColor ink("#2b1d49"), snow("#faf9ff"), mist("#c9c1eb"), mint("#79fff1"), violet("#7335c9");
struct Lane {
    int x, y;
    const char* title;
    const char* tip;
    float Parameters::*member;
    int multiplier;
};
constexpr Lane lanes[] = {
    {132,177,"Pitch","Manual transpose after correction, in semitones.",&Parameters::transposeSemitones,100},
    {668,177,"Formant","Shift the vocal envelope without moving the note.",&Parameters::formantSemitones,100},
    {342,360,"Correction","How far the detected pitch moves towards the target.",&Parameters::correction,100},
    {511,360,"Speed","Time for pitch correction to respond. 0 ms is immediate.",&Parameters::speedMs,1},
    {680,360,"Glide","Time to move between MIDI targets.",&Parameters::glideMs,1},
};

QPixmap artwork(const QString& name, QSize size) {
    // The host can ship just the editor; assets are optional and replaceable.
    const QFileInfo file(QCoreApplication::applicationDirPath()
                         + "/resources/neptunia/" + name + ".png");
    if (!file.isFile() || !file.isReadable() || file.size()<32 || file.size()>16*1024*1024)
        return {};
    QFile stream(file.absoluteFilePath());
    if (!stream.open(QIODevice::ReadOnly) || !stream.seek(stream.size()-12)
        || stream.read(12)!=QByteArray::fromHex("0000000049454e44ae426082")
        || !stream.seek(0)) return {};
    QImageReader reader(&stream, "png");
    reader.setAutoDetectImageFormat(false);
    if (reader.size() != size) return {};
    return QPixmap::fromImage(reader.read());
}

struct Skin {
    QPixmap shell = artwork("shell", {1600,912});
    QPixmap dial = artwork("encoder", {1782,1782});
    QPixmap toggle = artwork("switch", {304,88});
    QPixmap key = artwork("key", {384,96});
};

void caption(QPainter& p, QRectF bounds, QString value, int px, QColor color,
             Qt::Alignment alignment = Qt::AlignCenter, bool bold = true) {
    auto f = p.font();
    f.setBold(bold);
    f.setPixelSize(px);
    for (; px > 10 && QFontMetricsF(f).horizontalAdvance(value) > bounds.width(); )
        f.setPixelSize(--px);
    p.setFont(f);
    p.setPen(color);
    p.drawText(bounds, alignment, value);
}

void fill(QPainter& p, QRectF r, QColor c, double radius) {
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRoundedRect(r,radius,radius);
}

QString note(int midi) {
    if (midi < 0 || midi > 127) return QStringLiteral("—");
    static constexpr const char* names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    return QString::fromLatin1(names[midi%12]) + QString::number(midi/12-1);
}

int nearest(float hz) {
    return hz > 0 && std::isfinite(hz) ? qRound(69 + 12*std::log2(double(hz)/440.)) : -1;
}

// Keep the native list, focus, keyboard and accessibility behavior. Only
// the closed field is painted to match the recessed port display.
class Selector final : public QComboBox {
public:
    Selector(QWidget* parent, const QString& id, const QString& title)
        : QComboBox(parent) {
        setObjectName(id);
        setAccessibleName(title);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setMaxVisibleItems(12);
        view()->setStyleSheet(
            "QAbstractItemView {background:#292337; color:#f8f6ff; border:1px solid #625477;"
            "selection-background-color:#7045a7; selection-color:white; outline:none;}"
            "QAbstractItemView::item {min-height:28px; padding:2px 6px;}");
    }
    void setHint(const QString& hint) {
        setToolTip(hint);
        setAccessibleDescription(hint);
    }
    bool fullColor = true;
private:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double w=width(), h=height(), k=h/42.;
        p.scale(k,k);
        const double span=w/k;
        const auto border = hasFocus() ? violet : underMouse() ? ink : QColor("#9c98b3");
        fill(p,{0,1,span,41},QColor("#e4e0fa"),9);
        fill(p,{0,0,span,41},border,9);
        fill(p,{2,2,span-4,37},QColor("#171523"),7);
        fill(p,{3,5,span-6,33},QColor("#292536"),6);
        caption(p,{9,2,span-33,37},currentText(),16,fullColor?mint:mist);
        p.setPen(QPen(hasFocus()?mint:snow,2,Qt::SolidLine,Qt::RoundCap));
        p.drawPolyline(QPolygonF{{span-20,19},{span-15,24},{span-10,19}});
    }
};

class Switch final : public QAbstractButton {
public:
    enum Kind { Previous, Next, Chromatic };
    Switch(Kind kind, const Skin& skin, QWidget* parent)
        : QAbstractButton(parent), role(kind), art(skin) {
        setCheckable(role == Chromatic);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
    }
private:
    Kind role;
    const Skin& art;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const bool toggle = role == Chromatic;
        const int frame = toggle ? int(isChecked()) : 2*int(role)+int(isDown());
        const auto& atlas = toggle ? art.toggle : art.key;
        if (!isEnabled()) p.setOpacity(.42);
        if (!atlas.isNull()) {
            const int w = toggle ? 152 : 96;
            p.drawPixmap(rect(),atlas,{frame*w,0,w,atlas.height()});
        } else if (toggle) {
            fill(p,rect().adjusted(3,5,-3,-5),isChecked() ? violet : ink, height()/2.);
            const int d = height()-18;
            fill(p,QRectF(isChecked()?width()-d-8:8,9,d,d),isChecked()?mint:snow,d/2.);
        } else {
            fill(p,rect().adjusted(3,3,-3,-3),isDown()?ink:violet,7);
            caption(p,rect(),role==Previous?"−":"+",height()/2,snow);
        }
        if (hasFocus() || underMouse()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(hasFocus()?mint:snow,2));
            const double radius = toggle ? height()*.5 : 7.;
            p.drawRoundedRect(rect().adjusted(2,2,-2,-2),radius,radius);
        }
    }
};

// QDial keeps a native slider accessibility interface (cents for large
// controls). The painted pointer belongs to the manual control; the separate
// diamond tracks the DSP's effective shift, never a document parameter.
class Rotary final : public QDial {
public:
    Rotary(int index, const Skin& skin, QWidget* parent)
        : QDial(parent), number(index), art(skin) {
        const auto& spec = parameterSpecs[index];
        const auto& lane = lanes[index];
        setRange(qRound(spec.low*lane.multiplier),qRound(spec.high*lane.multiplier));
        setValue(qRound(spec.initial*lane.multiplier));
        setSingleStep(index<2 ? 100 : 1);
        setPageStep(index<2 ? 300 : index==2 ? 10 : 25);
        setObjectName("neptunia" + QString::fromLatin1(lane.title));
        setAccessibleName(QString::fromLatin1(lane.title)
                          + (index<2?" (cents)":index==2?" (%)":" (ms)"));
        setToolTip(QString::fromLatin1(lane.tip)
            + "\nDrag vertically. Shift: fine. Double-click: reset. Esc: cancel.");
        setAccessibleDescription(toolTip());
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::SizeVerCursor);
        setAttribute(Qt::WA_AcceptTouchEvents);
    }
    void setApplied(float st, bool active) {
        if (applied != st || lamp != active) {
            applied = st;
            lamp = active;
            update();
        }
    }
    std::function<void()> start, finish, restore;
    void cancel() {
        if (!moving) return;
        moving = false;
        restore();
    }
private:
    int number;
    const Skin& art;
    float applied = 0;
    bool moving = false, lamp = false;
    double anchor = 0, pending = 0;
    void beginAt(double y) {
        setFocus(Qt::MouseFocusReason);
        moving = true;
        anchor = y;
        pending = value();
        start();
    }
    void dragTo(double y, bool fine) {
        const double sensitivity = fine ? .1 : 1.;
        pending = std::clamp(pending + (anchor-y)*sensitivity*(maximum()-minimum())
                             / std::max(160.,height()*1.25),double(minimum()),double(maximum()));
        anchor = y;
        setValue(qRound(pending));
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton && !moving) beginAt(e->globalPosition().y());
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (moving) dragTo(e->globalPosition().y(),e->modifiers().testFlag(Qt::ShiftModifier));
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!moving || e->button()!=Qt::LeftButton) return;
        mouseMoveEvent(e);
        moving = false;
        finish();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button()==Qt::LeftButton && !moving)
            setValue(qRound(parameterSpecs[number].initial*lanes[number].multiplier));
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (moving) {
            if (e->key()==Qt::Key_Escape || e->matches(QKeySequence::Undo)) cancel();
            return;
        }
        if (e->modifiers() & Qt::ShiftModifier) {
            if (e->key()==Qt::Key_Right || e->key()==Qt::Key_Up) {setValue(value()+1);return;}
            if (e->key()==Qt::Key_Left || e->key()==Qt::Key_Down) {setValue(value()-1);return;}
        }
        QDial::keyPressEvent(e);
    }
    void wheelEvent(QWheelEvent* e) override {
        if (moving || !e->angleDelta().y()) { e->ignore(); return; }
        setValue(value() + (e->angleDelta().y()>0 ? 1 : -1)
                 * ((e->modifiers() & Qt::ShiftModifier) ? 1 : singleStep()));
        e->accept();
    }
    bool event(QEvent* e) override {
        if (e->type()==QEvent::TouchBegin || e->type()==QEvent::TouchUpdate
            || e->type()==QEvent::TouchEnd) {
            const auto* touch = static_cast<QTouchEvent*>(e);
            if (touch->points().size()!=1) cancel();
            else {
                const auto y = touch->points().front().globalPosition().y();
                if (e->type()==QEvent::TouchBegin && !moving) beginAt(y);
                else if (moving) {
                    dragTo(y,false);
                    if (e->type()==QEvent::TouchEnd) {
                        moving = false;
                        finish();
                    }
                }
            }
            e->accept();
            return true;
        }
        if (e->type()==QEvent::Hide || e->type()==QEvent::WindowDeactivate
            || e->type()==QEvent::UngrabMouse || e->type()==QEvent::TouchCancel) cancel();
        return QDial::event(e);
    }
    void paintEvent(QPaintEvent*) override {
        const bool big = number < 2;
        const auto norm = double(value()-minimum())/(maximum()-minimum());
        const auto angle = -135. + norm*270.;
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.translate(width()*.5,height()*.5);
        p.scale(width()/170.,height()/170.);
        for (int i=0; i<=24; ++i) {
            if (!big && i%2) continue;
            p.save();
            p.rotate(-135 + i*11.25);
            p.setPen(QPen(big?mist:ink,i%3 ? 1.5 : 2.5));
            p.drawLine(0,-78,0,i%3 ? -74 : -71);
            p.restore();
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(big?QColor("#28173d"):QColor("#a6a0bc"),4));
        p.drawArc(QRectF(-68,-68,136,136),225*16,-270*16);
        p.setPen(QPen(big?mint:violet,4,Qt::SolidLine,Qt::RoundCap));
        const int start = big ? 90 : 225;
        p.drawArc(QRectF(-68,-68,136,136),start*16,qRound((90-angle-start)*16));
        if (!art.dial.isNull()) {
            const int cell = qRound(norm*72);
            p.drawPixmap(QRect(-66,-66,132,132),art.dial,{cell%9*198,cell/9*198,198,198});
        } else {
            p.setPen(QPen(ink,8));
            p.setBrush(snow);
            p.drawEllipse(QPointF(),54,54);
            p.save();
            p.rotate(angle);
            p.setPen(QPen(violet,6,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(0,-47,0,-20);
            p.restore();
        }
        if (lamp) {
            p.save();
            p.rotate(std::clamp(double(applied),-12.,12.)*11.25);
            p.setPen(QPen(ink,1.5));
            p.setBrush(mint);
            p.drawPolygon(QPolygonF{{0,-84},{5,-77},{0,-70},{-5,-77}});
            p.restore();
        }
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(big?snow:violet,2,Qt::DashLine));
            p.drawEllipse(QPointF(),82,82);
        }
    }
};
} // namespace

struct Editor::Panel {
    Skin art;
    Editor& editor;
    Parameters draft{}, original{};
    Telemetry meter{};
    int address = 1, target = -1;
    int active = -1, lastInput = -2, lastTarget = -2;
    Rotary* dial[5]{};
    QDoubleSpinBox* fields[5]{};
    Switch *back, *forward, *chrome;
    QSpinBox* port;
    Selector *tonic, *scale;
    QString lastMode;
    double zoom = 1, left = 0, top = 0;

    explicit Panel(Editor& owner) : editor(owner) {
        auto make = [&](Switch::Kind role, QString id, QString label, QString tip) {
            auto* control = new Switch(role,art,&editor);
            control->setObjectName(id);
            control->setAccessibleName(label);
            control->setToolTip(tip);
            control->setAccessibleDescription(tip);
            return control;
        };
        tonic = new Selector(&editor,"neptuniaTonic","Tonic");
        tonic->addItems({"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"});
        scale = new Selector(&editor,"neptuniaScale","Scale");
        scale->addItems({"Chromatic","Major","Natural Minor","Harmonic Minor"});
        scale->setHint("Scale for Auto correction. A held MIDI note overrides the scale.");
        QObject::connect(tonic,&QComboBox::currentIndexChanged,&editor,[this](int n) {
            if (n>=0) change([&]{ draft.tonic=n; });
        });
        QObject::connect(scale,&QComboBox::currentIndexChanged,&editor,[this](int n) {
            if (n>=0) change([&]{ draft.scale=n; });
        });
        // Keep the original object name for host shortcuts and existing tests.
        chrome = make(Switch::Chromatic,"neptuniaChromatic","Auto correction",
                      "Correct to the selected scale when no MIDI note is held.");
        QObject::connect(chrome,&QAbstractButton::clicked,&editor,[this](bool on) {
            change([&]{ draft.chromatic = on; });
        });
        editor.setStyleSheet(
            "QDoubleSpinBox, QSpinBox, QLineEdit { background:transparent; padding:0; border:0; }"
            "QDoubleSpinBox, QSpinBox { border:1px solid transparent; border-radius:4px; }"
            "QDoubleSpinBox:focus, QSpinBox:focus { background:#433069; border-color:#84ffee; color:white; }"
            "QDoubleSpinBox[light=true], QDoubleSpinBox[light=true] QLineEdit { color:#291d43; }"
            "QDoubleSpinBox[light=true]:focus { background:#f6f2ff; border-color:#57358b; }"
            "QDoubleSpinBox[light=false], QDoubleSpinBox[light=false] QLineEdit { color:white; }"
            "QSpinBox, QSpinBox QLineEdit { color:#86ffef; }");
        for (int i=0; i<5; ++i) {
            dial[i] = new Rotary(i,art,&editor);
            dial[i]->start = [this,i] {
                active = i;
                original = draft;
                if (editor.onBeginEdit) editor.onBeginEdit();
            };
            dial[i]->finish = [this] {
                active = -1;
                if (editor.onEndEdit) editor.onEndEdit();
            };
            dial[i]->restore = [this] {
                active = -1;
                draft = original;
                sync();
                if (editor.onCancelEdit) editor.onCancelEdit();
                else {
                    if (editor.onEdited) editor.onEdited(draft,address);
                    if (editor.onEndEdit) editor.onEndEdit();
                }
            };
            auto* spin = fields[i] = new QDoubleSpinBox(&editor);
            const auto& spec = parameterSpecs[i];
            spin->setObjectName(dial[i]->objectName()+"Value");
            spin->setAccessibleName(QString::fromLatin1(lanes[i].title)+" value");
            spin->setToolTip(QString::fromLatin1(lanes[i].tip));
            spin->setProperty("light",i>=2);
            spin->setDecimals(i<2 ? 2 : 0);
            spin->setRange(spec.low,i==2 ? 100. : spec.high);
            spin->setSingleStep(i<2 ?.01:1);
            spin->setSuffix(i<2 ? " st" : i==2 ? " %" : " ms");
            spin->setAlignment(Qt::AlignCenter);
            spin->setKeyboardTracking(false);
            spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            QObject::connect(dial[i],&QDial::valueChanged,&editor,[this,i](int value) {
                change([&]{draft.*lanes[i].member = float(value)/lanes[i].multiplier;});
            });
            QObject::connect(spin,&QDoubleSpinBox::valueChanged,&editor,[this,i](double value) {
                change([&]{draft.*lanes[i].member = float(i==2?value*.01:value);});
            });
        }
        back = make(Switch::Previous,"neptuniaPrevious","Previous MIDI port","Previous internal MIDI port");
        port = new QSpinBox(&editor);
        port->setRange(1,256);
        port->setButtonSymbols(QAbstractSpinBox::NoButtons);
        port->setAlignment(Qt::AlignCenter);
        port->setKeyboardTracking(false);
        port->setObjectName("neptuniaPort");
        port->setAccessibleName("MIDI port");
        port->setToolTip("Use the same port number as the MIDI Out track.");
        forward = make(Switch::Next,"neptuniaNext","Next MIDI port","Next internal MIDI port");
        QObject::connect(back,&QAbstractButton::clicked,port,&QSpinBox::stepDown);
        QObject::connect(forward,&QAbstractButton::clicked,port,&QSpinBox::stepUp);
        QObject::connect(port,&QSpinBox::valueChanged,&editor,[this](int n) {
            change([&]{address = n; clearSignal();});
        });
        sync();
    }
    void clearSignal() {
        target = -1;
        meter = {};
        dial[0]->setApplied(0,false);
    }
    template<class Edit>
    void change(Edit edit) {
        const bool single = active<0;
        if (single && editor.onBeginEdit) editor.onBeginEdit();
        edit();
        sync();
        if (editor.onEdited) editor.onEdited(draft,address);
        if (single && editor.onEndEdit) editor.onEndEdit();
    }
    // Do not re-round the measured frequency: at a chromatic boundary
    // the detector may still be holding the previous note by design.
    int destination() const {
        if (target>=0) return target;
        if (meter.noteActive) return meter.midiNote;
        return draft.chromatic && meter.voiced ? meter.chromaticNote : -1;
    }
    void announce() {
        const int in = meter.voiced ? nearest(meter.inputHz) : -1;
        const int dest = destination();
        const bool midi = target>=0 || meter.noteActive;
        const QString mode = midi ? (draft.chromatic ? "MIDI override" : "MIDI target")
                           : draft.chromatic ? "Auto target" : "Waiting for MIDI";
        if (in==lastInput && dest==lastTarget && mode==lastMode) return;
        lastMode=mode;
        lastInput = in;
        lastTarget = dest;
        editor.setAccessibleDescription("Input: " + note(in) + ". Target: " + note(dest) + ". " + mode);
    }
    void sync() {
        announce();
        for (int i=0; i<5; ++i) {
            const QSignalBlocker blockDial(dial[i]), blockField(fields[i]);
            const float value = draft.*lanes[i].member;
            dial[i]->setValue(qRound(value*lanes[i].multiplier));
            const auto displayed = i==2 ? 100.*value : value;
            if (std::abs(fields[i]->value()-displayed) > .00001)
                fields[i]->setValue(displayed);
        }
        const QSignalBlocker keyBlock(tonic), scaleBlock(scale);
        tonic->setCurrentIndex(draft.tonic);
        scale->setCurrentIndex(draft.scale);
        // Keep both fields editable even with Auto off. Chromatic uses
        // all twelve semitones, but changing scales must recover the tonic.
        tonic->fullColor = draft.scale!=0;
        tonic->setHint(draft.scale ? "Root note of the selected scale."
                                  : "Tonic is stored. Chromatic uses all twelve notes.");
        tonic->update();
        chrome->setChecked(draft.chromatic);
        const QSignalBlocker block(port);
        if (port->value()!=address) port->setValue(address);
        back->setEnabled(address>1);
        forward->setEnabled(address<256);
        editor.update();
    }
    void layout() {
        zoom = std::min(editor.width()/800.,editor.height()/456.);
        left = (editor.width()-800*zoom)*.5;
        top = (editor.height()-456*zoom)*.5;
        auto move = [&](QWidget* w,int x,int y,int width,int h,int fontsize=0) {
            w->setGeometry(qRound(left+zoom*(x-.5*width)),qRound(top+zoom*(y-.5*h)),
                           qRound(width*zoom),qRound(h*zoom));
            if (fontsize) {
                auto f = w->font();
                f.setBold(true);
                f.setPixelSize(qRound(fontsize*zoom));
                w->setFont(f);
                w->setStyleSheet(QStringLiteral("font-weight:bold; font-size:%1px;").arg(f.pixelSize()));
            }
        };
        for (int i=0; i<5; ++i) {
            const int d = i<2 ? 170 : 92;
            move(dial[i],lanes[i].x,lanes[i].y,d,d);
            move(fields[i],lanes[i].x,i<2 ? 273 : 429,126,i<2 ? 30 : 24,i<2 ? 18 : 15);
        }
        move(port,136,381,88,44,28);
        move(back,63,381,48,48);
        move(forward,209,381,48,48);
        move(tonic,332,34,78,42,15);
        move(scale,518,34,172,42,15);
        move(chrome,721,34,76,44);
    }
    void display(QPainter& p) {
        const auto leftAlign = Qt::AlignVCenter|Qt::AlignLeft;
        const auto rightAlign = Qt::AlignVCenter|Qt::AlignRight;
        const bool voiced = meter.voiced && meter.inputHz > 0;
        const int routed = target>=0 ? target : meter.noteActive ? meter.midiNote : -1;
        const int requested = destination();
        const auto subtitle = routed>=0 ? "MIDI TARGET" : draft.chromatic ? "AUTO TARGET" : "MIDI TARGET";
        caption(p,{259,98,118,22},"INPUT",12,mist);
        caption(p,{419,98,123,22},subtitle,12,mist);
        caption(p,{259,117,118,44},note(voiced ? nearest(meter.inputHz):-1),34,snow);
        caption(p,{419,117,123,44},note(requested),34,mint);
        p.setPen(QPen(mist,2.25,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(388,139,410,139);
        p.drawLine(404,133,410,139);
        p.drawLine(404,145,410,139);
        auto hz = [](double frequency){ return QString::number(frequency,'f',1)+" Hz"; };
        caption(p,{259,160,118,18},voiced ? hz(meter.inputHz) : "No pitch",13,mist);
        caption(p,{419,160,123,18},requested>=0 ? hz(440.*std::exp2((requested-69.)/12.))
                   : draft.chromatic ? "Listening" : "Waiting",13,mist);
        fill(p,{269,189,262,1},QColor("#53496f"),0);
        caption(p,{269,195,160,23},"APPLIED SHIFT",12,mist,leftAlign);
        const QString shift = !voiced ? QStringLiteral("—")
            : (meter.appliedSemitones>0 ? QStringLiteral("+") : QString())
            + QString::number(meter.appliedSemitones,'f',2)+" st";
        caption(p,{417,195,114,23},shift,15,mint,rightAlign);
        // A MIDI jump can exceed the manual +/-12 st transpose range.
        const double semitones = voiced ? double(meter.appliedSemitones) : 0.;
        const int span = 12*int(std::clamp(std::ceil(std::abs(semitones)/12.),1.,12.));
        const double amount = std::clamp(semitones/span,-1.,1.);
        fill(p,{275,226,250,4},QColor("#53496f"),2);
        fill(p,{400+std::min(amount,0.)*125,226,std::abs(amount)*125,4},mint,2);
        for (int j=-2;j<=2;++j) {
            const double x=400+62.5*j;
            fill(p,{x-.75,223,1.5,10},mist,.75);
            caption(p,{x-21,235,42,18},(j>0?QStringLiteral("+"):QString())+QString::number(j*span/2),12,mist);
        }
        if (voiced) {
            p.setBrush(mint);
            p.setPen(QPen(ink,1));
            p.drawEllipse(QPointF(400+amount*125,228),4.8,4.8);
        }
        const auto routing = routed<0 ? QStringLiteral("Match MIDI Out")
                           : draft.chromatic ? QStringLiteral("MIDI override")
                           : "MIDI  ·  "+note(routed);
        caption(p,{38,414,196,22},routing,13,ink);
    }
    void paint(QPainter& p) {
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.translate(left,top);
        p.scale(zoom,zoom);
        if (!art.shell.isNull()) p.drawPixmap(0,0,800,456,art.shell);
        else {
            fill(p,{3,3,794,450},QColor("#deddec"),25);
            fill(p,{3,64,794,234},QColor("#57338a"),7);
            fill(p,{242,81,316,198},QColor("#222034"),15);
            fill(p,{36,351,200,60},QColor("#222034"),12);
            fill(p,{28,28,40,13},violet,3);
            fill(p,{42,14,13,40},violet,3);
        }
        const auto leftAlign = Qt::AlignVCenter|Qt::AlignLeft;
        const auto rightAlign = Qt::AlignVCenter|Qt::AlignRight;
        caption(p,{80,12,148,42},"NEPTUNIA",25,ink,leftAlign);
        caption(p,{231,13,54,42},"Tonic",15,ink,rightAlign);
        caption(p,{375,13,49,42},"Scale",15,ink,rightAlign);
        caption(p,{615,13,59,42},"Auto",16,ink,rightAlign);
        for (int i=0; i<5; ++i)
            caption(p,{lanes[i].x-75.,i<2?70.:400.,150,i<2?27.:21.},
                    QString::fromLatin1(lanes[i].title),i<2?17:14,i<2?snow:ink);
        caption(p,{36,315,200,31},"MIDI port",17,ink);
        display(p);
    }
};

Editor::Editor(QWidget* parent) : QWidget(parent), panel(std::make_unique<Panel>(*this)) {
    setObjectName("neptuniaEditor");
    setAccessibleName("Neptunia pitch corrector");
    setMinimumSize(720,410);
    resize(800,456);
    panel->layout();
    setProperty("hasNeptuniaSkin",!panel->art.shell.isNull() && !panel->art.dial.isNull()
                && !panel->art.toggle.isNull() && !panel->art.key.isNull());
    for (auto* rotary : panel->dial) rotary->installEventFilter(this);
}
Editor::~Editor() {
    // Drop callbacks before QWidget tears down the child controls.
    for (auto* rotary : panel->dial) {
        rotary->removeEventFilter(this);
        rotary->restore = []{};
    }
}
void Editor::setParameters(const Parameters& value) {
    panel->draft = value;
    panel->draft.tonic = std::clamp(value.tonic,0,11);
    panel->draft.scale = std::clamp(value.scale,0,3);
    for (int i=0; i<5; ++i) {
        const auto& spec = parameterSpecs[i];
        auto& current = panel->draft.*lanes[i].member;
        current = std::isfinite(current) ? std::clamp(current,spec.low,spec.high) : spec.initial;
    }
    panel->sync();
}
Parameters Editor::parameters() const { return panel->draft; }

void Editor::setPort(int n) {
    const int next = std::clamp(n,1,256);
    if (next == panel->address) return;
    panel->address = next;
    panel->clearSignal();
    panel->sync();
}
int Editor::port() const { return panel->address; }

void Editor::setTarget(int midi) {
    panel->target = midi>=0 && midi<=127 ? midi : -1;
    panel->announce();
    update();
}
void Editor::setTelemetry(const Telemetry& snapshot) {
    auto& t = panel->meter;
    t = snapshot;
    if (!std::isfinite(t.inputHz) || t.inputHz<=0 || !std::isfinite(t.appliedSemitones))
        t.voiced = false;
    panel->announce();
    panel->dial[0]->setApplied(t.voiced ? t.appliedSemitones : 0,t.voiced);
    update();
}
void Editor::resizeEvent(QResizeEvent*) { panel->layout(); }
void Editor::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    panel->paint(painter);
}
bool Editor::eventFilter(QObject* object, QEvent* e) {
    if (e->type()==QEvent::ShortcutOverride && panel->active>=0
        && (static_cast<QKeyEvent*>(e)->key()==Qt::Key_Escape
            || static_cast<QKeyEvent*>(e)->matches(QKeySequence::Undo))) {
        e->accept();
        return true;
    }
    return QWidget::eventFilter(object,e);
}
} // namespace neptunia
