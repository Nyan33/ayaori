// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "src/devices/ui/controls.hpp"
#include <QDialog>
#include <QDoubleSpinBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainterPath>
#include <QScreen>
#include <QShortcut>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace ui {
namespace hardware=ayaori::devices::ui;
using devices::KinuPatch;
using devices::KinuFrame;
using devices::KinuPresets;
using devices::KinuSignal;

namespace {
enum class Chart { A,B,Output,Envelope,Filter,Motion };
constexpr double tau=2*std::numbers::pi;
class Scope final:public QWidget {
    KinuPatch& patch;
    Chart mode;
    QColor hue;
    QString title;
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF screen=QRectF(rect()).adjusted(3,24,-3,-4);
        hardware::well(p,screen);
        auto r=screen.adjusted(6,5,-6,-5);
        auto line=QRectF(5,1,width()-10,21);
        text(p,line,title,hue,12,true);
        const auto readout=[&](QString value){
            text(p,line,value,dim,11,false,Qt::AlignVCenter|Qt::AlignRight,true);
        };
        p.save();p.setClipRect(r);
        for(int i=1;i<12;++i){
            p.setPen(i==6?QColor("#343c44"):QColor("#262d33"));
            auto x=r.left()+r.width()*i/12.;
            p.drawLine(QPointF(x,r.top()),QPointF(x,r.bottom()));
        }
        for(int i=1;i<4;++i){
            p.setPen(i==2?QColor("#3a424a"):QColor("#262d33"));
            auto y=r.top()+r.height()*i/4.;
            p.drawLine(QPointF(r.left(),y),QPointF(r.right(),y));
        }
        KinuSignal sig;sig.prepare(patch,Rate);KinuFrame frame(patch);
        auto draw=[&](QColor c,double weight,auto value){
            QPainterPath path;
            for(int i=0;i<=320;++i){
                const double t=i/320.;
                QPointF point(r.left()+t*r.width(),r.center().y()-.47*r.height()*value(t));
                if(i)path.lineTo(point);else path.moveTo(point);
            }
            p.strokePath(path,QPen(c,weight,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        };
        QString caption;
        if(mode==Chart::A||mode==Chart::B){
            int pos=mode==Chart::A?patch.morphA:patch.morphB;
            caption=QString::number(pos)+" / 100";
            auto table=[&](int at,double t){
                double k=at*.01-.5;
                return .56*sig.wave(t-k*.09,at)-k*.81;
            };
            for(int i=0;i<=100;i+=5){
                auto c=hue;c.setAlpha(63);
                draw(c,.8,[&](double t){return table(i,t);});
            }
            draw(hue,2.,[&](double t){return table(pos,t);});
        }else if(mode==Chart::Output){
            caption="A3";
            for(int i=1;i>=0;--i)draw(i?violet:sea,1.5,[&](double t){
                const auto v=sig.oscillators(t*3.,220.,frame);return .88*(i?v.right:v.left);
            });
        }else if(mode==Chart::Envelope){
            const int gate=Rate*(patch.attack+patch.decay+200)/1000;
            const auto duration=gate+sig.releaseFrames();
            caption=QString::number(duration/double(Rate),'f',2)+" s";
            draw(hue,1.8,[&](double t){return sig.envelope(int(t*duration),gate)*1.95-.98;});
        }else if(mode==Chart::Filter){
            // A short DFT on the GUI thread shows the *actual* filtered
            // harmonics of A, not an unrelated biquad response.
            caption="A  ·  220 Hz";
            constexpr int N=128,bins=32;
            KinuPatch source=patch;
            source.tuneA=source.spread=0;sig.prepare(source,Rate);
            frame.blend=0;
            std::array<double,N> sample{};
            for(int i=0;i<N;++i)sample[i]=sig.oscillators(i/double(N),220.,frame).left;
            for(int k=1;k<=bins;++k){
                double re=0.,im=0.;
                for(int i=0;i<N;++i){
                    re+=sample[i]*std::cos(tau*k*i/N);im-=sample[i]*std::sin(tau*k*i/N);
                }
                const auto level=std::clamp(1.+std::log10(std::max(1.e-6,std::hypot(re,im)*2./N))/3.,0.,1.);
                const auto h=std::max(1.,level*r.height());
                auto color=hue;color.setAlphaF(.3+.7*level);
                p.fillRect(QRectF(r.left()+r.width()*(k-1)/bins,r.bottom()-h,r.width()/bins-1.6,h),color);
            }
        }else{
            caption="1 s";
            draw(hue,1.8,[&](double t){return patch.depth*.01*std::sin(tau*t*patch.rate100*.01);});
        }
        p.restore();readout(caption);
    }
public:
    Scope(KinuPatch& state,Chart chart,QColor color,QString name):patch(state),mode(chart),hue(color),title(name){
        setMinimumHeight(69);setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);setAccessibleName(name);
    }
};

class Audition final:public QWidget {
    int selected=-1,focusNote=60;
    std::function<void(int)> trigger;
    static constexpr int whiteCount=22;
    static constexpr int notes[]={0,2,4,5,7,9,11};
    int noteAt(int key)const{return 48+12*(key/7)+notes[key%7];}
    QRectF keyRect(int index,bool black) const {
        const double step=(width()-4.)/whiteCount,start=2.+index*step;
        if(black)return {start+step*.67,1.,step*.64,height()*.62};
        return {start,2.,step-1.,height()-5.};
    }
    void play(QPointF pos){
        if(!rect().contains(pos.toPoint())){selected=-1;update();return;}
        for(bool black:{true,false})for(int i=0;i<whiteCount;++i){
            if(black&&(i==whiteCount-1||noteAt(i+1)==noteAt(i)+1))continue;
            if(!keyRect(i,black).contains(pos))continue;
            int n=noteAt(i)+int(black);
            if(selected!=n){focusNote=selected=n;trigger(n);update();}return;
        }
    }
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton)play(e->position());}
    void mouseMoveEvent(QMouseEvent* e)override{if(e->buttons()&Qt::LeftButton)play(e->position());}
    void mouseReleaseEvent(QMouseEvent*)override{selected=-1;update();}
    void keyPressEvent(QKeyEvent* e)override{
        if(e->key()==Qt::Key_Left||e->key()==Qt::Key_Right)
            focusNote=std::clamp(focusNote+(e->key()==Qt::Key_Left?-1:1),48,84);
        else if(e->key()==Qt::Key_Space||e->key()==Qt::Key_Return)trigger(focusNote);
        else return QWidget::keyPressEvent(e);
        update();
    }
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),seam);
        for(bool black:{false,true})for(int i=0;i<whiteCount;++i){
            if(black&&(i==whiteCount-1||noteAt(i+1)==noteAt(i)+1))continue;
            auto r=keyRect(i,black);
            auto n=noteAt(i)+int(black);
            QLinearGradient g(r.topLeft(),r.bottomLeft());
            g.setColorAt(0,black?QColor("#141619"):QColor("#858d93"));
            g.setColorAt(.2,black?QColor("#24262a"):QColor("#cdd0cf"));
            g.setColorAt(.86,black?QColor("#41444b"):QColor("#e4e6e5"));
            g.setColorAt(.91,black?QColor("#545860"):QColor("#f1f3f1"));
            g.setColorAt(.94,black?QColor("#181b20"):QColor("#a5aaad"));
            p.setPen(seam);p.setBrush(n==selected?QBrush(amber):QBrush(g));p.drawRoundedRect(r,2,2);
            if(n%12==0)text(p,r.adjusted(0,0,0,-6),noteName(n),slab,10,true,Qt::AlignBottom|Qt::AlignHCenter);
            if(hasFocus()&&focusNote==n)p.fillRect(r.adjusted(4,r.height()-6,-4,-3),amber);
        }
    }
public:
    explicit Audition(std::function<void(int)> hit):trigger(std::move(hit)){
        setFocusPolicy(Qt::StrongFocus);setObjectName("kinuKeys");setAccessibleName("Audition keys");
        setToolTip("Click or slide across the keys • Left / Right, then Space to audition");
    }
};
}
class KinuEditor final : public QDialog {
    Window& w;
    int bus;
    KinuPatch patch;
    int level;
    QComboBox *presets,*parameter;
    Button *automate,*removeLane;
    Button *power,*play;
    QVector<Scope*> plots;
    QVector<hardware::Dial*> knobs;
    QTimer previewTimer;
    bool editing=false;
    devices::Instrument& source() const{return w.song.rack.instruments[bus];}
    Target target() const {return {KinuTargets[parameter->currentIndex()],bus+1};}
    void syncAutomation(){
        const bool active=w.song.find(target());
        automate->setToolTip(active?"Edit automation clip":"Create automation clip");
        automate->setChecked(active);removeLane->setEnabled(active);
        const std::array<QString,4> names{"kinuMorphA","kinuMorphB","kinuBlend","kinuCutoff"};
        for(int i=0;i<4;++i){
            bool controlled=w.song.find({KinuTargets[i],bus+1});
            auto* knob=findChild<QWidget*>(names[i]);
            knob->setEnabled(!controlled);
            knob->setToolTip(controlled?"Driven by a Kinu automation clip in F8":
                             "Drag or scroll • Ctrl: fine • Alt: reset • Right-click: type");
        }
    }
    void redraw(){
        int index=-1;
        for(int i=0;i<int(KinuPresets.size());++i)if(patch==KinuPresets[i].patch)index=i;
        presets->setCurrentIndex(index);
        for(auto* graph:plots)graph->update();
        for(auto* dial:knobs)dial->update();
        power->setChecked(source().enabled);
        play->symbol=w.sound.playing()?G::Pause:G::Play;
        play->update();
    }
    void publishPreview(){
        if(!editing||!source().kinu||!w.sound.playing())return;
        auto draft=w.song;
        auto& current=draft.rack.instruments[bus];current.kinu=patch;current.levelDb10=level;
        w.sound.publish(compile(draft));
    }
    void finish(bool apply){
        if(!editing)return;
        editing=false;previewTimer.stop();
        if(!source().kinu)return;
        if(apply&&(source().levelDb10!=level||*source().kinu!=patch)){
            w.edit([this]{source().kinu=patch;source().levelDb10=level;});
        }else{
            if(w.sound.playing())w.sound.publish(compile(w.song));
            refresh();
        }
    }
    bool cancel(){
        for(auto* dial:knobs)if(dial->cancelGesture())return true;
        return false;
    }
    void setPatch(int index){
        if(index<0||index>=int(KinuPresets.size())||!source().kinu)return;
        w.edit([&]{source().kinu=KinuPresets[index].patch;});
    }
    void reject() override {if(!cancel())QDialog::reject();}
    void hideEvent(QHideEvent* e)override{cancel();QDialog::hideEvent(e);}
    QHBoxLayout* section(QBoxLayout* row,int weight,Chart chart,QColor color,QString name){
        auto panel=new QWidget;panel->setObjectName("instrumentSection");
        panel->setAttribute(Qt::WA_StyledBackground);
        panel->setStyleSheet("#instrumentSection{background:#282d33;border-top:1px solid #444a53;"
                             "border-bottom:1px solid #111419;border-radius:4px;}");
        auto col=column(panel,6,2);
        auto display=new Scope(patch,chart,color,name);plots.push_back(display);col->addWidget(display,8);
        auto strip=new QHBoxLayout;strip->setSpacing(1);col->addLayout(strip,10);
        row->addWidget(panel,weight);return strip;
    }
    void dial(QHBoxLayout* layout,QString id,int& field,hardware::DialSpec spec){
        hardware::Edits events{
            [this]{editing=true;},
            [this]{redraw();if(!previewTimer.isActive())previewTimer.start();},
            [this]{finish(true);},
            [this]{finish(false);}
        };
        auto* knob=new hardware::Dial(field,std::move(spec),std::move(events));
        knob->setObjectName("kinu"+id);knobs.push_back(knob);layout->addWidget(knob,1);
    }
public:
    explicit KinuEditor(Window& owner,int target):QDialog(&owner),w(owner),bus(target),
            patch(*source().kinu),level(source().levelDb10){
        setObjectName("kinuEditor");setWindowTitle("Kinu  ·  "+trackName[bus]);
        setStyleSheet("#kinuEditor{background:#171a1e;}");
        setWindowFlag(Qt::WindowMinMaxButtonsHint);
        auto box=column(this,7,5);
        auto head=row(bar(box,47),5,7);
        label(head,"Kinu",ink,22,true);gap(head,3);
        label(head,trackName[bus],trackColor[bus],13,true);
        power=button(head,G::Sound,"Enable or bypass Kinu",[this]{
            auto old=w.song;source().enabled=!source().enabled;
            if(!w.commit(old))redraw();
        },34,true);power->setCheckable(true);power->setObjectName("kinuPower");
        gap(head);
        button(head,G::Back,"Previous preset",[this]{
            int i=presets->currentIndex();setPatch(i<=0?int(KinuPresets.size())-1:i-1);
        });
        presets=new QComboBox;presets->setObjectName("kinuPreset");presets->setAccessibleName("Kinu preset");
        presets->setMinimumWidth(144);presets->setMaximumWidth(260);
        for(auto& tone:KinuPresets)presets->addItem(QString::fromUtf8(tone.name.data(),qsizetype(tone.name.size())));
        presets->setPlaceholderText("Edited sound");
        head->addWidget(presets,2);
        connect(presets,&QComboBox::activated,this,[this](int i){setPatch(i);});
        button(head,G::Forward,"Next preset",[this]{setPatch((presets->currentIndex()+1)%int(KinuPresets.size()));})
            ->setObjectName("kinuNext");
        head->addStretch(1);
        parameter=new QComboBox;parameter->setObjectName("kinuTarget");
        parameter->setAccessibleName("Automation target");
        for(auto id:KinuTargets)parameter->addItem(QString::fromWCharArray(describe({id,1})->name));
        parameter->setMinimumWidth(95);head->addWidget(parameter);
        automate=button(head,G::Automation,"Create automation clip",[this]{
            const auto param=this->target();
            hide();w.automation(param);
            if(w.mode!=View::Automation){refresh();show();activateWindow();}
        });
        automate->setObjectName("kinuAutomate");automate->setCheckable(true);
        removeLane=button(head,G::Minus,"Remove automation clip",[this]{
            const auto param=this->target();
            w.edit([&]{std::erase_if(w.song.automation,[&](auto& a){return a.target==param;});});
        });
        removeLane->setObjectName("kinuRemoveLane");
        connect(parameter,&QComboBox::currentIndexChanged,this,[this]{syncAutomation();});
        gap(head);
        button(head,G::Undo,"Undo",[this]{if(!cancel())w.undo();});
        button(head,G::Redo,"Redo",[this]{if(!cancel())w.undo(true);});
        gap(head);
        button(head,G::Stop,"Stop project",[this]{w.stop();redraw();},37,true);
        play=button(head,G::Play,"Play or pause project",[this]{w.togglePlay();redraw();},41,true);
        auto top=new QHBoxLayout;auto lower=new QHBoxLayout;top->setSpacing(5);lower->setSpacing(5);
        box->addLayout(top,1);box->addLayout(lower,1);
        auto a=section(top,24,Chart::A,sea,"Oscillator A");
        auto b=section(top,34,Chart::B,violet,"Oscillator B");
        auto mix=section(top,34,Chart::Output,ink,"Stereo mix");
        auto env=section(lower,40,Chart::Envelope,amber,"Amplitude");
        auto filter=section(lower,31,Chart::Filter,blue,"Low-pass");
        auto lfo=section(lower,21,Chart::Motion,sea,"LFO");
        KinuPatch init;
        auto percent=[](QString name,int value){return hardware::DialSpec{name,0,100,value,1," %"};};
        auto pitch=[](int value){return hardware::DialSpec{"Tune",-24,24,value,1," st"};};
        dial(a,"MorphA",patch.morphA,percent("Morph A",init.morphA));
        dial(a,"TuneA",patch.tuneA,pitch(init.tuneA));
        dial(b,"MorphB",patch.morphB,percent("Morph B",init.morphB));
        dial(b,"TuneB",patch.tuneB,pitch(init.tuneB));
        dial(b,"FineB",patch.fineB,{"Fine",-100,100,init.fineB,1," ct"});
        dial(mix,"Blend",patch.blend,percent("Blend",init.blend));
        dial(mix,"Spread",patch.spread,percent("Spread",init.spread));
        dial(mix,"Level",level,{"Level",-600,60,-60,10," dB",false,hardware::signedDb,5});
        dial(env,"Attack",patch.attack,{"Attack",1,3000,init.attack,1," ms",true});
        dial(env,"Decay",patch.decay,{"Decay",5,3000,init.decay,1," ms",true});
        dial(env,"Sustain",patch.sustain,percent("Sustain",init.sustain));
        dial(env,"Release",patch.release,{"Release",5,4000,init.release,1," ms",true});
        dial(filter,"Cutoff",patch.cutoff,{"Cutoff",40,18000,init.cutoff,1," Hz",true,hardware::frequency,10});
        dial(filter,"Edge",patch.edge,percent("Edge",init.edge));
        dial(filter,"Sweep",patch.sweep,{"Env",-36,36,init.sweep,1," st"});
        dial(lfo,"Rate",patch.rate100,{"Rate",5,2000,init.rate100,100," Hz",true,{},5});
        dial(lfo,"Depth",patch.depth,percent("Depth",init.depth));
        auto keys=new Audition([this](int n){
            if(!w.sound.audition(w.song,bus,n,104))w.status->setText("No compatible 48 kHz stereo output for preview.");
        });
        keys->setFixedHeight(w.prefs.touch?83:74);box->addWidget(keys);
        for(auto shortcut:{QKeySequence::Undo,QKeySequence::Redo}){
            auto* command=new QShortcut(QKeySequence(shortcut),this);
            connect(command,&QShortcut::activated,this,[this,shortcut]{if(!cancel())w.undo(shortcut==QKeySequence::Redo);});
        }
        previewTimer.setSingleShot(true);previewTimer.setInterval(34);
        connect(&previewTimer,&QTimer::timeout,this,[this]{publishPreview();});
        connect(&w.pulse,&QTimer::timeout,this,[this]{
            if(isVisible()&&(play->symbol==G::Pause)!=w.sound.playing()){
                play->symbol=w.sound.playing()?G::Pause:G::Play;play->update();
            }
        });
        redraw();syncAutomation();
        auto available=w.screen()->availableSize()-QSize(40,70);
        resize(QSize(976,646).boundedTo(available));
    }
    int channel() const{return bus;}
    void refresh(){
        if(!source().kinu){hide();return;}
        if(!editing){patch=*source().kinu;level=source().levelDb10;redraw();syncAutomation();}
    }
};
void Window::editKinu(int target){
    if(target<0||target>=3||!song.rack.instruments[target].kinu)return;
    if(instrumentEditor&&instrumentEditor->channel()!=target)syncKinu(true);
    if(!instrumentEditor)instrumentEditor=new KinuEditor(*this,target);
    instrumentEditor->refresh();instrumentEditor->show();
    instrumentEditor->raise();instrumentEditor->activateWindow();
}
void Window::syncKinu(bool close){
    if(!instrumentEditor)return;
    if(close){
        auto* old=instrumentEditor;instrumentEditor=nullptr;
        old->hide();delete old;
    }else if(instrumentEditor->isVisible())instrumentEditor->refresh();
}
} // namespace ui
