// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
#include "window.hpp"
#include "browser.hpp"
#include "kinu_region.hpp"
#include "kinu_matrix.hpp"
#include "kinu_fx_panel.hpp"
#include "src/devices/codec.hpp"
#include <QFileDialog>
#include <QFutureWatcher>
#include "../portable/dialog.hpp"
#include <QStandardItemModel>
#include <QStackedWidget>
#include <QTabBar>
#include <QtConcurrent/QtConcurrentRun>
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
                const int age=int(t*3.*Rate/220.);
                const auto v=patch.expanded()?sig.at(age*220./Rate,220.,age,Rate,frame):sig.oscillators(t*3.,220.,frame);
                return .88*(i?v.right:v.left);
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
            if(patch.osc[0].sample||patch.osc[1].sample){
                caption="A3  ·  mix";frame.blend=patch.blend;sig.prepare(patch,Rate);
                for(int i=0;i<N;++i){
                    int age=Rate*patch.attack/1000+i;
                    auto y=sig.at(age*220./Rate,220.,age,4*Rate,frame);
                    sample[i]=.5*(y.left+y.right);
                }
            }else for(int i=0;i<N;++i)sample[i]=sig.oscillators(i/double(N),220.,frame).left;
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
    struct Layer {
        KinuSourcePanel* panel=nullptr;
        QComboBox *mode=nullptr,*root=nullptr;
        QStackedWidget* screen=nullptr;
        KinuRegion* wave=nullptr;
        Button *loop=nullptr,*track=nullptr,*clear=nullptr;
        QSpinBox* fade=nullptr;
        hardware::Dial *morph=nullptr,*start=nullptr;
        int offset=0;
        quint64 ticket=0;
    };
    Layer layers[2];
    KinuMatrix* matrix=nullptr;
    KinuFxPanel* fx=nullptr;
    QLabel* notice=nullptr;
    QTimer clearNotice;
    ayaori::portable::Location patchHome=ayaori::portable::Location::builtin(
        pathOf(QCoreApplication::applicationDirPath()),"org.ayaori.kinu");
    void message(const QString& words,bool error=false){
        notice->setStyleSheet(error?"color:#f98680":"color:#aab1bb");
        notice->setText(QFontMetrics(notice->font()).elidedText(words,Qt::ElideMiddle,
                                                                 std::max(120,notice->width())));
        notice->setToolTip(words.toHtmlEscaped());clearNotice.start(error?7500:4200);
    }
    void applyWave(int n,const QString& path,const SamplePtr& clip){
        if(!source().kinu||!clip||!clip->valid()){message("Cannot read this WAV. Choose a mono or stereo file up to 30 seconds.",true);return;}
        const int root=wavKey(path);
        w.edit([&]{source().kinu->osc[n].load(clip,root);});
        message(QFileInfo(path).fileName()+"   ·   "+keyLabel(root));
    }
    void readWave(int n,const QString& path){
        if(!source().kinu||path.isEmpty())return;
        auto& layer=layers[n];const auto ticket=++layer.ticket;
        auto prior=source().kinu->osc[n];
        auto guard=w.libraryTicket[bus];
        auto task=new QFutureWatcher<SamplePtr>(this);
        message("Reading "+QFileInfo(path).fileName());
        connect(task,&QFutureWatcher<SamplePtr>::finished,this,[this,n,path,ticket,guard,prior,task]{
            task->deleteLater();
            if(ticket!=layers[n].ticket||!isVisible()||!source().kinu||w.libraryTicket[bus]!=guard)return;
            if(source().kinu->osc[n]!=prior||editing){
                message("Oscillator changed while reading. Drop the WAV again.",true);return;
            }
            applyWave(n,path,task->result());
        });
        task->setFuture(QtConcurrent::run([path]{
            try{
                QFileInfo f(path);
                if(f.isFile()&&!f.isSymLink()&&f.suffix().compare("wav",Qt::CaseInsensitive)==0)
                    return readWav(pathOf(path));
            }catch(...){}
            return SamplePtr{};
        }));
    }
    bool receive(int n,const QMimeData& data,bool apply){
        if(!source().kinu||editing)return false;
        if(data.hasFormat("application/x-ayaori-sample")){
            bool valid=false;
            auto id=data.data("application/x-ayaori-sample").toUInt(&valid);
            if(!valid||id!=w.browser->sequence||!w.browser->sample)return false;
            if(apply){++layers[n].ticket;applyWave(n,w.browser->selection,w.browser->sample);}
            return true;
        }
        const auto files=data.urls();
        if(files.size()!=1||!files.front().isLocalFile()||!files.front().host().isEmpty())return false;
        auto path=files.front().toLocalFile();
        if(!QDir::isAbsolutePath(path)||path.startsWith("//")||!path.endsWith(".wav",Qt::CaseInsensitive))return false;
        if(apply)readWave(n,path);
        return true;
    }
    void openSample(int n){
        QFileDialog dialog(this,"Load oscillator WAV",w.browser->current,"Wave files (*.wav *.WAV)");
        if(w.testing)dialog.setOption(QFileDialog::DontUseNativeDialog);
        dialog.setFileMode(QFileDialog::ExistingFile);
        if(dialog.exec()==QDialog::Accepted&&!dialog.selectedFiles().isEmpty())readWave(n,dialog.selectedFiles().first());
        refresh();
    }
    void patchFile(bool save){
        if(!source().kinu||editing)return;
        try {
            if(save){
                auto blob=devices::encodePatch(source());
                const auto path=ayaori::portable::saveDialog(this,patchHome,"Save Kinu sound","kinu",
                    {reinterpret_cast<const unsigned char*>(blob.data()),blob.size()});
                if(!path.isEmpty())message("Saved  "+path);
                return;
            }
            QFileDialog dialog(this,"Load Kinu sound",ayaori::portable::initialFolder(patchHome),
                               "Kinu patch (*.kinu)");
            if(w.testing)dialog.setOption(QFileDialog::DontUseNativeDialog);
            dialog.setObjectName("kinuFile");
            dialog.setFileMode(QFileDialog::ExistingFile);
            dialog.setAcceptMode(QFileDialog::AcceptOpen);
            if(dialog.exec()!=QDialog::Accepted||dialog.selectedFiles().isEmpty())return;
            const auto path=dialog.selectedFiles().first();
            const QFileInfo f(path);
            if(f.suffix().compare("kinu",Qt::CaseInsensitive)!=0||f.isSymLink()){
                message("Choose a .kinu file, not a link.",true);return;
            }
            QFile file(path);
            if(!f.isFile()||f.size()<=0||f.size()>qint64(devices::MaxPatchBytes)||!file.open(QIODevice::ReadOnly))
                throw std::runtime_error("Bad patch");
            const auto bytes=file.read(qint64(devices::MaxPatchBytes)+1);
            if(bytes.size()!=f.size())throw std::runtime_error("Incomplete patch");
            auto loaded=devices::decodePatch({bytes.constData(),size_t(bytes.size())});
            ++layers[0].ticket;++layers[1].ticket;
            w.edit([&]{source()=std::move(loaded);});
            message("Loaded  "+QDir::toNativeSeparators(path));
        }catch(...){message(save?"Could not encode this Kinu sound.":"Cannot open this Kinu patch.",true);}
    }
    void syncLayer(int n){
        auto& layer=layers[n];auto& src=patch.osc[n];
        const QSignalBlocker mode(layer.mode),root(layer.root),fade(layer.fade);
        layer.mode->setCurrentIndex(int(src.sample));layer.screen->setCurrentIndex(int(src.sample));
        layer.root->setCurrentIndex(src.root);layer.fade->setValue(src.fadeMs);
        layer.track->setChecked(src.tracking);layer.loop->setChecked(src.loop);
        layer.root->setEnabled(src.tracking);layer.clear->setVisible(bool(src.audio));
        layer.root->setVisible(src.sample);layer.track->setVisible(src.sample);
        layer.loop->setVisible(src.sample);layer.fade->setVisible(src.sample&&src.loop);
        layer.start->setVisible(src.sample);layer.morph->setVisible(!src.sample);
        if(src.sample&&src.audio)layer.offset=qRound(1000.*src.first/std::max(1,src.last-1));
        layer.morph->setEnabled(!src.sample&&!w.song.find({n?Param::MorphB:Param::MorphA,bus+1}));
        if(src.sample)layer.morph->setToolTip("Table morph is retained while this oscillator plays a WAV.");
        layer.wave->update();
    }
    void makeLayer(QBoxLayout* row,int n){
        auto& layer=layers[n];auto& src=patch.osc[n];
        const QString code=n?"B":"A",id="kinu"+code;
        const auto color=n?violet:sea;
        auto* panel=layer.panel=new KinuSourcePanel;
        panel->setObjectName(id+"Panel");row->addWidget(panel,1);
        panel->accept=[this,n](const QMimeData& data,bool apply){return receive(n,data,apply);};
        auto body=column(panel,6,3);
        auto head=new QHBoxLayout;head->setSpacing(4);body->addLayout(head);
        label(head,code,color,16,true);
        auto mode=layer.mode=new Selector;
        mode->setObjectName(id+"Mode");mode->setAccessibleName("Oscillator "+code+" source");
        mode->addItems({"Wavetable","Sample"});mode->setMinimumWidth(94);
        head->addWidget(mode);
        button(head,G::Folder,"Load WAV in "+code+" or drop it anywhere on this oscillator",
               [this,n]{openSample(n);},28)->setObjectName(id+"Browse");
        layer.clear=button(head,G::Clear,"Remove WAV from "+code,[this,n]{
            ++layers[n].ticket;
            w.edit([&]{
                auto& s=source().kinu->osc[n];int gain=s.gain,pan=s.pan;
                s={};s.gain=gain;s.pan=pan;
            });
        },26);layer.clear->setObjectName(id+"Clear");
        head->addStretch();
        auto root=layer.root=new Selector;root->setObjectName(id+"Root");
        root->setToolTip("Root note • C4 is MIDI 60");root->setAccessibleName("Root note "+code);
        for(int i=0;i<128;++i)root->addItem(keyLabel(i));
        root->setFixedWidth(65);head->addWidget(root);
        layer.track=button(head,G::Piano,"Pitch follows keys and slides",[this,n]{
            w.edit([&]{auto& src=source().kinu->osc[n];src.tracking=!src.tracking;});
        },28);layer.track->setCheckable(true);layer.track->setObjectName(id+"Tracking");
        layer.loop=button(head,G::Loop,"Loop region",[this,n]{
            w.edit([&]{auto& src=source().kinu->osc[n];src.loop=!src.loop;});
        },28);layer.loop->setCheckable(true);layer.loop->setObjectName(id+"Loop");
        auto fade=layer.fade=new QSpinBox;fade->setRange(0,250);fade->setSuffix(" ms");
        fade->setToolTip("Crossfade length • limited to half the loop");
        fade->setAccessibleName("Loop crossfade "+code);fade->setObjectName(id+"Fade");
        fade->setKeyboardTracking(false);fade->setFixedWidth(79);head->addWidget(fade);
        connect(mode,&QComboBox::currentIndexChanged,this,[this,n](int index){
            if(index==1&&!patch.osc[n].audio){openSample(n);return;}
            ++layers[n].ticket;
            w.edit([&]{source().kinu->osc[n].sample=index==1;});
        });
        connect(root,&QComboBox::currentIndexChanged,this,[this,n](int key){
            if(key>=0)w.edit([&]{source().kinu->osc[n].root=key;});
        });
        connect(fade,&QSpinBox::valueChanged,this,[this,n](int v){w.edit([&]{source().kinu->osc[n].fadeMs=v;});});
        auto screen=layer.screen=new QStackedWidget;screen->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        auto scope=new Scope(patch,n?Chart::B:Chart::A,color,"Table position");plots.push_back(scope);
        screen->addWidget(scope);
        auto wave=layer.wave=new KinuRegion(src,color);wave->setObjectName(id+"Wave");
        wave->setAccessibleName("WAV region "+code);
        wave->begin=[this]{editing=true;};
        wave->updateDraft=[this]{redraw();if(!previewTimer.isActive())previewTimer.start();};
        wave->finish=[this](bool ok){finish(ok);};
        screen->addWidget(wave);body->addWidget(screen,9);
        auto strip=new QHBoxLayout;strip->setSpacing(1);body->addLayout(strip,8);
        KinuPatch init;
        dial(strip,"Morph"+code,n?patch.morphB:patch.morphA,{"Morph "+code,0,100,n?init.morphB:init.morphA,1," %"});
        layer.morph=knobs.back();
        hardware::Edits events{
            [this]{editing=true;},
            [this,n]{
                auto& s=patch.osc[n];if(!s.audio)return;
                const bool full=s.loopIn==s.first&&s.loopOut==s.last;
                s.first=qRound(layers[n].offset*.001*(s.last-1));
                s.loopIn=full&&!s.loop?s.first:std::max(s.first,s.loopIn);
                s.loopOut=std::max(s.loopOut,s.loopIn+1);
                redraw();if(!previewTimer.isActive())previewTimer.start();
            },
            [this]{finish(true);},[this]{finish(false);}
        };
        auto* start=layer.start=new hardware::Dial(layer.offset,{"Start",0,1000,0,10," %"},std::move(events));
        start->setObjectName("kinuStart"+code);start->setMinimumSize(61,94);
        start->setToolTip("Start as a percentage of the region up to End");
        start->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        knobs.push_back(start);strip->addWidget(start,1);
        dial(strip,"Tune"+code,n?patch.tuneB:patch.tuneA,{"Tune",-24,24,n?init.tuneB:init.tuneA,1," st"});
        dial(strip,"Fine"+code,n?patch.fineB:patch.fineA,{"Fine",-100,100,n?init.fineB:init.fineA,1," ct"});
        dial(strip,"Gain"+code,src.gain,{"Level",0,100,100,1," %"});
        dial(strip,"Pan"+code,src.pan,{"Pan",-100,100,0,1,"",false,[](int pan){
            return pan?QString::number(std::abs(pan))+(pan<0?" L":" R"):QString("C");
        }});
    }
    devices::Instrument& source() const{return w.song.rack.instruments[bus];}
    Target target() const {return {KinuParams[parameter->currentIndex()],bus+1};}
    void syncAutomation(){
        // Never invite a new lane for an inaudible table in Sample mode.
        // Existing lanes stay editable/removable and resume on switching back.
        const QSignalBlocker block(parameter);
        auto* choices=qobject_cast<QStandardItemModel*>(parameter->model());
        for(int i=0;i<2;++i){
            const bool available=!patch.osc[i].sample||w.song.find({KinuParams[i],bus+1});
            if(choices&&choices->item(i)){
                choices->item(i)->setEnabled(available);
                choices->item(i)->setToolTip(patch.osc[i].sample?"Only audible in Wavetable mode":"");
            }
            if(!available&&parameter->currentIndex()==i)parameter->setCurrentIndex(2);
        }
        const bool active=w.song.find(target());
        automate->setToolTip(active?"Show automation clip":"Create automation clip");
        automate->setChecked(active);removeLane->setEnabled(active);
        const std::array<QString,8> names{"kinuMorphA","kinuMorphB","kinuBlend","kinuCutoff",
                                          "kinuMacro1","kinuMacro2","kinuMacro3","kinuMacro4"};
        for(int i=0;i<int(KinuParams.size());++i){
            bool controlled=w.song.find({KinuParams[i],bus+1});
            auto* knob=findChild<QWidget*>(names[i]);
            if(auto* dial=dynamic_cast<hardware::Dial*>(knob);dial && !dial->parameterMenu){
                dial->parameterMenu=[this,i](QPoint pos,std::function<void()> exact){
                    w.showAutomationMenu(pos,{KinuParams[i],bus+1},std::move(exact));
                };
            }
            if(i<2&&patch.osc[i].sample){knob->setEnabled(false);continue;}
            knob->setEnabled(!controlled);
            knob->setToolTip(controlled?"Driven by a Kinu automation clip in the arrangement":
                             "Drag or scroll • Ctrl: fine • Alt: reset • Right-click: automation or type");
        }
    }
    void redraw(){
        int index=-1;
        for(int i=0;i<int(KinuPresets.size());++i)if(patch==KinuPresets[i].patch)index=i;
        presets->setCurrentIndex(index);
        syncLayer(0);syncLayer(1);
        if(matrix)matrix->refresh();
        if(fx)fx->refresh();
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
        w.sound.publish(w.compileLive(draft));
    }
    void finish(bool apply){
        if(!editing)return;
        editing=false;previewTimer.stop();
        if(!source().kinu)return;
        if(apply&&(source().levelDb10!=level||*source().kinu!=patch)){
            w.edit([this]{source().kinu=patch;source().levelDb10=level;});
        }else{
            if(w.sound.playing())w.sound.publish(w.compileLive(w.song));
            refresh();
        }
    }
    bool cancel(){
        if(matrix&&matrix->cancelGesture())return true;
        if(fx&&fx->cancelGesture())return true;
        for(auto& layer:layers)if(layer.wave&&layer.wave->cancelDrag())return true;
        for(auto* dial:knobs)if(dial->cancelGesture())return true;
        return false;
    }
    void setPatch(int index){
        if(index<0||index>=int(KinuPresets.size())||!source().kinu)return;
        ++layers[0].ticket;++layers[1].ticket;
        w.edit([&]{source().kinu=KinuPresets[index].patch;});
    }
    void reject() override {if(!cancel())QDialog::reject();}
    void hideEvent(QHideEvent* e)override{++layers[0].ticket;++layers[1].ticket;cancel();QDialog::hideEvent(e);}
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
        knob->setMinimumSize(61,94);knob->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        knob->setObjectName("kinu"+id);knobs.push_back(knob);layout->addWidget(knob,1);
    }
public:
    explicit KinuEditor(Window& owner,int target):QDialog(&owner),w(owner),bus(target),
            patch(*source().kinu),level(source().levelDb10){
        setObjectName("kinuEditor");setWindowTitle("Kinu  ·  "+w.trackTitle(bus));
        setStyleSheet("#kinuEditor{background:#171a1e;}");
        setWindowFlag(Qt::WindowMinMaxButtonsHint);
        auto box=column(this,7,5);
        auto head=row(bar(box,47),5,7);
        label(head,"Kinu",ink,22,true);gap(head,3);
        label(head,w.trackTitle(bus),trackColor[bus],13,true);
        power=button(head,G::Sound,"Enable or bypass Kinu",[this]{
            auto old=w.song;source().enabled=!source().enabled;
            if(!w.commit(old))redraw();
        },34,true);power->setCheckable(true);power->setObjectName("kinuPower");
        gap(head);
        button(head,G::Back,"Previous preset",[this]{
            int i=presets->currentIndex();setPatch(i<=0?int(KinuPresets.size())-1:i-1);
        });
        presets=new Selector;presets->setObjectName("kinuPreset");presets->setAccessibleName("Kinu preset");
        presets->setMinimumWidth(144);presets->setMaximumWidth(260);
        for(auto& tone:KinuPresets)presets->addItem(QString::fromUtf8(tone.name.data(),qsizetype(tone.name.size())));
        presets->setPlaceholderText("Edited sound");
        head->addWidget(presets,2);
        connect(presets,&QComboBox::activated,this,[this](int i){setPatch(i);});
        button(head,G::Forward,"Next preset",[this]{setPatch((presets->currentIndex()+1)%int(KinuPresets.size()));})
            ->setObjectName("kinuNext");
        head->addStretch(1);
        parameter=new Selector;parameter->setObjectName("kinuTarget");
        parameter->setAccessibleName("Automation target");
        for(auto id:KinuParams)parameter->addItem(QString::fromWCharArray(describe({id,1})->name));
        parameter->setMinimumWidth(95);head->addWidget(parameter);
        automate=button(head,G::Automation,"Create automation clip",[this]{
            const auto param=this->target();
            hide();w.automation(param);
            if(!w.song.find(param)){refresh();show();activateWindow();}
        });
        automate->setObjectName("kinuAutomate");automate->setCheckable(true);
        removeLane=button(head,G::Minus,"Remove automation clip",[this]{
            const auto param=this->target();
            if(auto* selected=w.song.clipById(w.arrange->selectedId);selected && selected->target==param)
                w.removeAutomation(selected->id);
            else if(auto* first=w.song.find(param))w.removeAutomation(first->id);
        });
        removeLane->setObjectName("kinuRemoveLane");
        connect(parameter,&QComboBox::currentIndexChanged,this,[this]{syncAutomation();});
        gap(head);
        button(head,G::Undo,"Undo",[this]{if(!cancel())w.undo();});
        button(head,G::Redo,"Redo",[this]{if(!cancel())w.undo(true);});
        gap(head);
        button(head,G::Stop,"Stop project",[this]{w.stop();redraw();},37,true);
        play=button(head,G::Play,"Play or pause project",[this]{w.togglePlay();redraw();},41,true);
        auto nav=new QHBoxLayout;nav->setSpacing(4);box->addLayout(nav);
        auto pages=new QStackedWidget;pages->setObjectName("kinuPages");box->addWidget(pages,1);
        auto soundPage=new QWidget;
        auto work=column(soundPage,0,5);pages->addWidget(soundPage);
        auto tabs=new QTabBar;tabs->setObjectName("kinuTabs");tabs->setAccessibleName("Instrument pages");
        tabs->setExpanding(false);tabs->setDrawBase(false);
        tabs->addTab("Sound");tabs->addTab("Matrix");tabs->addTab("FX");nav->addWidget(tabs);gap(nav);
        connect(tabs,&QTabBar::currentChanged,pages,&QStackedWidget::setCurrentIndex);
        hardware::Edits gestures{
            [this]{editing=true;},
            [this]{redraw();if(!previewTimer.isActive())previewTimer.start();},
            [this]{finish(true);},
            [this]{finish(false);}
        };
        matrix=new KinuMatrix(patch,gestures);pages->addWidget(matrix);
        fx=new KinuFxPanel(patch,gestures);pages->addWidget(fx);
        notice=label(nav,"",dim,12);notice->setTextFormat(Qt::PlainText);
        notice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);nav->setStretchFactor(notice,1);
        clearNotice.setSingleShot(true);
        connect(&clearNotice,&QTimer::timeout,this,[this]{notice->clear();notice->setToolTip({});});
        button(nav,G::Folder,"Load a portable Kinu sound",[this]{patchFile(false);},30)->setObjectName("kinuOpen");
        button(nav,G::Save,"Save a portable Kinu sound with audio",[this]{patchFile(true);},30)->setObjectName("kinuSave");
        auto top=new QHBoxLayout;auto lower=new QHBoxLayout;top->setSpacing(5);lower->setSpacing(5);
        work->addLayout(top,55);work->addLayout(lower,45);
        makeLayer(top,0);makeLayer(top,1);
        auto env=section(lower,4,Chart::Envelope,amber,"Amplitude");
        auto filter=section(lower,3,Chart::Filter,blue,"Low-pass");
        auto lfo=section(lower,2,Chart::Motion,sea,"LFO");
        auto mix=section(lower,3,Chart::Output,ink,"Stereo mix");
        KinuPatch init;
        auto percent=[](QString name,int value){return hardware::DialSpec{name,0,100,value,1," %"};};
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
        resize(QSize(1080,728).boundedTo(available));
    }
    int channel() const{return bus;}
    void refresh(){
        if(!source().kinu){hide();return;}
        if(!editing){patch=*source().kinu;level=source().levelDb10;redraw();syncAutomation();}
    }
};
void Window::editKinu(int target){
    if(target<0||target>=devices::Master||!song.rack.instruments[target].kinu)return;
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
