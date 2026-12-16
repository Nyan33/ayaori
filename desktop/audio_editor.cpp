// SPDX-License-Identifier: GPL-3.0-only
#include "audio_editor.hpp"
#include "project_browser.hpp"
#include "audio_clip_view.hpp"
#include "window.hpp"
#include "channels.hpp"
#include "selector.hpp"
#include <QApplication>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScreen>
#include <QSignalBlocker>
#include <QStyleOptionSpinBox>
#include <QStyle>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
// Keep the native spin editor, step repeat, wheel and keyboard behaviour.
// The platform's dark-theme arrows can be black on charcoal. Paint only
// those two subcontrols, using the style's own rectangles for hit alignment.
template<class Spin>
class StepField final:public Spin {
    void paintEvent(QPaintEvent* e) override{
        Spin::paintEvent(e);
        QStyleOptionSpinBox style;
        this->initStyleOption(&style);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing,true);
        for(bool up:{true,false}){
            const auto part=up?QStyle::SC_SpinBoxUp:QStyle::SC_SpinBoxDown;
            const auto button=this->style()->subControlRect(QStyle::CC_SpinBox,&style,part,this);
            if(button.isEmpty())continue;
            const bool enabled=this->isEnabled() && style.stepEnabled.testFlag(
                up?QAbstractSpinBox::StepUpEnabled:QAbstractSpinBox::StepDownEnabled);
            const bool active=enabled && style.activeSubControls.testFlag(part);
            const bool down=active && style.state.testFlag(QStyle::State_Sunken);
            drawKeycap(p,button,down,false,active);
            const auto mid=QRectF(button).center()+QPointF(0,down?1:0);
            const auto sign=up?1.:-1.;
            p.setPen(QPen(active?amber:enabled?ink:low,1.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{mid+QPointF(-3,sign),mid+QPointF(0,-1.5*sign),mid+QPointF(3,sign)});
        }
    }
};
class Cap final:public QPushButton {
    KeyFocus keyboard;
public:
    Cap(const QString& name,const QString& title,int height):QPushButton(title){
        setObjectName(name);setAccessibleName(title);setAutoDefault(false);
        setFont(type(13,true));setFixedHeight(height);
    }
    bool event(QEvent* e) override{keyboard.observe(e);return QPushButton::event(e);}
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);
        drawKeycap(p,rect(),isDown(),false,isEnabled() && underMouse(),keyboard.visible(this));
        const int offset=isDown()?1:0;
        ui::text(p,rect().translated(0,offset),text(),isEnabled()?(isDefault()?amber:ink):low,
                 13,true,Qt::AlignCenter);
    }
};
class Trim final:public QWidget {
    bool right=false,dragging=false;
    const SampleSlot& slot;
    int xAt(int frame) const{
        return area().left()+int(std::lround(double(frame)*area().width()/slot.data->frames()));
    }
    void moveHandle(int x){
        const auto frame=int(std::lround(double(x-area().left())*slot.data->frames()/area().width()));
        if(right)change(slot.first,std::clamp(frame,slot.first+1,slot.data->frames()));
        else change(std::clamp(frame,0,slot.end()-1),slot.end());
    }
public:
    std::function<void(int,int)> change;
    double playhead=-1;
    explicit Trim(const SampleSlot& s,bool touch):slot(s){
        setObjectName("audioWaveform");setAccessibleName("Clip start and end");
        setToolTip("Drag the nearest marker to trim. Double-click to use the entire WAV.");
        setCursor(Qt::SizeHorCursor);setMinimumHeight(touch?122:128);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    }
    QRect area() const{return rect().adjusted(9,8,-9,-22);}
    void mousePressEvent(QMouseEvent* e) override{
        if(e->button()!=Qt::LeftButton)return;
        const int x=e->position().toPoint().x();
        right=x>(xAt(slot.first)+xAt(slot.end()))/2;
        dragging=true;moveHandle(x);
    }
    void mouseMoveEvent(QMouseEvent* e) override{
        if(dragging)moveHandle(e->position().toPoint().x());
    }
    void mouseReleaseEvent(QMouseEvent* e) override{
        if(dragging){dragging=false;moveHandle(e->position().toPoint().x());}
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override{
        if(e->button()==Qt::LeftButton){dragging=false;change(0,slot.data->frames());}
    }
    void paintEvent(QPaintEvent*) override{
        QPainter p(this);
        p.fillRect(rect(),floorInk);p.setPen(seam);p.drawRoundedRect(rect().adjusted(0,0,-1,-1),4,4);
        const auto r=area();
        const int a=xAt(slot.first),b=xAt(slot.end());
        const int lanes=slot.data->channels;
        const double duration=double(slot.data->frames())/slot.data->rate;
        const auto whole=slot.sampler(true);
        p.fillRect(a,r.y(),b-a,r.height(),sea.darker(455));
        const double step=std::pow(10.,std::floor(std::log10(duration*70./r.width())));
        double stride=step;
        for(auto scale:{2.,5.,10.}){
            if(stride*r.width()/duration>=70)break;
            stride=step*scale;
        }
        // Time ruler is in original seconds, independent of the fit/pitch.
        for(int i=0;i*stride<duration;++i){
            const int x=r.left()+int(std::lround(i*stride*r.width()/duration));
            line(p,x,r.top(),x,r.bottom(),slab);
            if(x+45<r.right())ui::text(p,QRect(x+2,r.bottom()+2,68,16),
                QString::number(i*stride,'g',4)+" s",low,10,false,Qt::AlignVCenter|Qt::AlignLeft,true);
        }
        for(int ch=0;ch<lanes;++ch){
            const int y=r.y()+(2*ch+1)*r.height()/(2*lanes);
            line(p,r.left(),y,r.right(),y,grid);
        }
        drawWaveform(p,r,whole,low,true);
        p.save();p.setClipRect(QRect(a,r.y(),b-a,r.height()));
        drawWaveform(p,r,whole,sea,true);p.restore();
        for(int x:{a,b})line(p,x,r.top(),x,r.bottom(),amber);
        p.setPen(Qt::NoPen);p.setBrush(amber);
        p.drawPolygon(QPolygon{{a,r.top()},{a+9,r.top()},{a,r.top()+10}});
        p.drawPolygon(QPolygon{{b,r.top()},{b-9,r.top()},{b,r.top()+10}});
        if(playhead>=0){
            const int x=a+int(std::lround((b-a)*playhead));
            line(p,x,r.top(),x,r.bottom(),ink);
        }
    }
};
class ClipEditor final:public QDialog {
    Window& w;
    const int track,index;
    const quint64 ticket;
    const SampleSlot initial;
    SampleSlot draft;
    const ClockMap time;
    const int keyHeight;
    bool pending=false,preparing=false;
    unsigned generation=0;
    std::optional<unsigned> audition;
    Button *play,*stop,*loop;
    int columns=0;
    QScrollArea* scroll;
    QGridLayout* fields;
    std::vector<QWidget*> cells;
    QLabel *name,*format,*status,*amountLabel;
    Cap *apply,*replace;
    QWidget *sampler,*vocal;
    Trim* wave;
    Selector *mode,*fit;
    QDoubleSpinBox *first,*end,*pitch,*amount,*formant;
    QSpinBox* count;
    std::array<int,4> lengths{};
    AudioRegion& clip(){return *draft.region;}
    double seconds() const{return double(draft.frames())/draft.data->rate;}
    void message(const QString& text,bool error=false){
        status->setText(text);status->setStyleSheet("color:"+(error?red:sea).name());
    }
    void positionFields(){
        const int next=scroll->viewport()->width()>=600?4:2;
        if(next==columns)return;
        columns=next;
        for(auto* cell:cells)fields->removeWidget(cell);
        for(int i=0;i<4;++i)fields->setColumnStretch(i,i<columns?1:0);
        for(int i=0;i<int(cells.size());++i)fields->addWidget(cells[i],i/columns,i%columns);
    }
    QLabel* field(QWidget* widget,const QString& id,const QString& caption){
        auto* cell=new QWidget;
        auto* box=column(cell,0,3);
        auto* title=label(box,caption,dim,12,true);
        title->setBuddy(widget);
        widget->setObjectName(id);widget->setAccessibleName(caption);
        widget->setFixedHeight(keyHeight);widget->setMinimumWidth(0);
        widget->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        box->addWidget(widget);cells.push_back(cell);
        return title;
    }
    QDoubleSpinBox* decimal(){
        auto* box=new StepField<QDoubleSpinBox>;
        box->setKeyboardTracking(false);box->setFont(type(13,false,true));
        box->setStyleSheet("QDoubleSpinBox { background:palette(shadow); padding:3px; border:1px solid palette(mid);"
                           "border-radius:3px; } QDoubleSpinBox:focus {border:1px solid palette(highlight);}");
        return box;
    }
    bool ownsPreview() const{
        return audition && w.sound.previewing() && *audition==w.sound.previewGeneration();
    }
    void stopPreview(){
        ++generation;
        if(ownsPreview())w.sound.stopPreview();
        audition.reset();preparing=false;
        play->setChecked(false);stop->setEnabled(false);
        wave->playhead=-1;wave->update();
    }
    void updateHead(){
        if(!audition)return;
        if(!ownsPreview()){stopPreview();return;}
        const int frame=w.sound.previewPosition();
        const auto span=audioSpan(draft,time);
        if(frame<0 || !span.valid())return;
        const int at=frame+span.first;
        int n=0;
        while(n+1<clip().repeats && at>=span.boundary(time,n+1))++n;
        if(span.ticks && !time.boundaries.empty()){
            const auto tick=time.tick(at);
            const auto fraction=double(at-time.frame(tick))/std::max(1,time.frame(tick+1)-time.frame(tick));
            wave->playhead=(tick+fraction-span.firstTick-n*span.ticks)/span.ticks;
        }else{
            const int start=span.boundary(time,n);
            wave->playhead=double(at-start)/(span.boundary(time,n+1)-start);
        }
        wave->update();
    }
    auto analyseAsync() const{
        return QtConcurrent::run([slot=draft,clock=time]{
            try{return prepareAudio(slot,clock);}
            catch(const std::exception&){return AudioPlaybackPtr{};}
        });
    }
    void preview(){
        if(pending || !audioSpan(draft,time).valid())return;
        stopPreview();
        const auto serial=generation;
        const auto epoch=w.sound.previewGeneration();
        preparing=true;play->setChecked(true);stop->setEnabled(true);
        // Long, heavily looped clips should not block window interaction.
        // Old results may finish, but cannot steal the output after a trim,
        // new playback, Stop, Cancel or another browser preview.
        auto* task=new QFutureWatcher<AudioPlaybackPtr>(this);
        connect(task,&QFutureWatcher<AudioPlaybackPtr>::finished,this,[this,task,serial,epoch]{
            task->deleteLater();
            if(serial!=generation)return;
            preparing=false;
            if(w.sound.previewGeneration()!=epoch){stopPreview();return;}
            if(!task->result() || !w.sound.previewClip(task->result(),loop->isChecked())){
                stopPreview();message("Cannot preview. Check the audio output.",true);return;
            }
            audition=w.sound.previewGeneration();
            updateHead();
        });
        task->setFuture(analyseAsync());
    }
    void updateTrim(){
        QSignalBlocker a(first),b(end);
        const auto frames=draft.data->frames();
        const double rate=draft.data->rate;
        first->setRange(0,(draft.end()-1)/rate);first->setValue(draft.first/rate);
        end->setRange((draft.first+1)/rate,frames/rate);end->setValue(draft.end()/rate);
        wave->update();
    }
    void trim(int a,int b){
        if(a==draft.first && b==draft.end())return;
        draft.first=a;draft.last=b==draft.data->frames()?0:b;
        updateTrim();refresh();
    }
    void setFit(AudioFit value){
        auto& r=clip();
        lengths[int(r.fit)]=r.amount;
        r.fit=value;
        auto& ticks=lengths[int(value)];
        const int bpm=w.song.value(Tempo,r.tick);
        if(!ticks){
            if(value==AudioFit::SourceBpm)ticks=bpm*100;
            else if(value==AudioFit::Beats)ticks=std::clamp(int(std::lround(seconds()*bpm/60.)),1,128)*PPQ;
            else if(value==AudioFit::Seconds)ticks=std::max(1,int(std::lround(seconds()*1000)));
        }
        r.amount=ticks;
        QSignalBlocker guard(amount);
        amount->setEnabled(value!=AudioFit::Original);
        switch(value){
        case AudioFit::Original:
            amountLabel->setText("Source length");
            amount->setDecimals(3);amount->setRange(0,30);amount->setSuffix(" s");
            break;
        case AudioFit::SourceBpm:
            amountLabel->setText("Source tempo");
            amount->setDecimals(2);amount->setRange(20,400);amount->setSingleStep(1);
            amount->setSuffix(" BPM");amount->setValue(ticks/100.);break;
        case AudioFit::Beats:
            amountLabel->setText("Length in beats");
            amount->setDecimals(4);amount->setRange(1./PPQ,128);amount->setSingleStep(.25);
            amount->setSuffix("");amount->setValue(double(ticks)/PPQ);break;
        case AudioFit::Seconds:
            amountLabel->setText("Duration");
            amount->setDecimals(3);amount->setRange(.001,120);amount->setSingleStep(.1);
            amount->setSuffix(" s");amount->setValue(ticks/1000.);break;
        }
        amount->setAccessibleName(amountLabel->text());
        refresh();
    }
    void refresh(){
        stopPreview();
        const auto& r=clip();
        const auto span=audioSpan(draft,time);
        const bool linked=r.fit!=AudioFit::Original && r.mode==AudioMode::Resample;
        QSignalBlocker lock(pitch),duration(amount);
        pitch->setEnabled(!linked);
        vocal->setVisible(r.mode==AudioMode::Vocal);
        pitch->setRange(linked?-320:-12,linked?320:12);
        pitch->setToolTip(linked?"Resample links pitch to duration. Choose Original for manual pitch.":
                         "Semitones. Type decimals for fine tuning.");
        if(r.fit==AudioFit::Original)amount->setValue(seconds());
        apply->setEnabled(!pending && span.valid());
        sampler->setEnabled(apply->isEnabled() && w.freeTrack()>=0);
        replace->setEnabled(!pending);play->setEnabled(apply->isEnabled());
        if(pending){message("Reading WAV…");return;}
        if(!span.valid()){message("Clip would run past the end of the project.",true);return;}
        const double length=double(span.end-span.first)/time.rate;
        pitch->setValue(linked?12.*std::log2(seconds()*r.repeats/length):r.cents/100.);
        const auto detail=linked?"Pitch follows time":r.mode==AudioMode::Resample?"Time follows pitch":
                           span.ticks?"Follows project tempo":"Fixed time";
        message(QString::number(length,'f',3)+" s  ·  "+detail);
    }
    void sourceDetails(const QString& title){
        name->setText(title);name->setToolTip(title.toHtmlEscaped());
        const auto& s=*draft.data;
        format->setText(QString("WAV  ·  %1 kHz  ·  %2").arg(s.rate/1000.,0,'g',5).arg(s.channels==2?"Stereo":"Mono"));
        updateTrim();
    }
    void replaceSource(){
        stopPreview();
        const auto file=QFileDialog::getOpenFileName(this,"Replace clip source",{},"Wave audio (*.wav *.WAV)",
                                                       nullptr,w.testing?QFileDialog::DontUseNativeDialog:QFileDialog::Options{});
        if(file.isEmpty())return;
        struct Result {SamplePtr media;QString error;};
        auto* task=new QFutureWatcher<Result>(this);
        pending=true;refresh();
        connect(task,&QFutureWatcher<Result>::finished,this,[this,task,file]{
            const auto result=task->result();task->deleteLater();pending=false;
            if(!result.media){refresh();message(result.error,true);return;}
            draft.data=result.media;
            draft.first=draft.last=0;
            if(!clip().label.empty())clip().label=trackLabel(QFileInfo(file).completeBaseName()).toUtf8().toStdString();
            sourceDetails(QFileInfo(file).completeBaseName());
            refresh();
        });
        task->setFuture(QtConcurrent::run([file]{
            try{return Result{readSourceWav(pathOf(file)),{}};}
            catch(const std::exception& e){return Result{{},QString::fromUtf8(e.what())};}
        }));
    }
    void commitDraft(bool create=false,bool whole=false,AudioPlaybackPtr ready={}){
        if(pending || !audioSpan(draft,time).valid())return;
        auto& lane=w.song.tracks[track];
        if(w.libraryTicket[track]!=ticket || index>=lane.audioCount() ||
           lane.audioAt(index).data!=initial.data || lane.audioAt(index)!=initial){
            apply->setEnabled(false);sampler->setEnabled(false);
            message("This source changed. Reopen the clip.",true);return;
        }
        auto& slot=lane.audioAt(index);
        const int to=create?w.freeTrack():-1;
        if(create && to<0){message("Make room for a sampler track.",true);return;}
        const auto length=audioSpan(draft,time);
        if(!ready && slot!=draft && (clip().mode==AudioMode::Vocal || length.end-length.first>10*time.rate)){
            pending=true;scroll->setEnabled(false);refresh();message("Preparing clip…");
            auto* task=new QFutureWatcher<AudioPlaybackPtr>(this);
            connect(task,&QFutureWatcher<AudioPlaybackPtr>::finished,this,[this,task,create,whole]{
                task->deleteLater();
                if(!isVisible())return;
                pending=false;scroll->setEnabled(true);refresh();
                if(!task->result()){message("Cannot prepare the clip. Try a shorter selection.",true);return;}
                // Keep the worker's plan alive until the new session owns it.
                commitDraft(create,whole,task->result());
            });
            task->setFuture(analyseAsync());
            return;
        }
        if(slot!=draft || create){
            const auto before=std::make_unique<Song>(w.song);
            slot=draft;
            if(!assets::sameSource(initial.data,slot.data)){
                // Replacing a clip unplaces its old recording. Only deleting
                // an item from Project removes it from the document.
                assets::forgetRetained(w.song,slot.data);
                assets::rememberAudio(w.song,initial,lane.name);
            }
            if(create){
                // Only the raw recording and optional cut are shared. Pitch,
                // duration and repeats continue to belong to the audio clip.
                ++w.libraryTicket[to];
                w.song.tracks[to].sample=draft.sampler(whole);
                w.activateTrack(to,(clip().label.empty()?w.trackTitle(track):QString::fromStdString(clip().label))+" Sampler");
            }
            if(!w.commit(*before)){
                if(create)w.select(track,0);
                message("Cannot apply this clip. Check its length and repeats.",true);return;
            }
        }
        accept();
        if(create){w.select(to,0);w.changeView(View::Piano);}
    }
    void resizeEvent(QResizeEvent* e) override{
        QDialog::resizeEvent(e);positionFields();
    }
public:
    ClipEditor(Window& owner,int t,int i):QDialog(&owner),w(owner),track(t),index(i),ticket(w.libraryTicket[t]),
        initial(w.song.tracks[t].audioAt(index)),draft(initial),time(timelineRange(w.song,Rate,MaxSongTicks)),
        keyHeight(w.prefs.touch?44:34){
        const auto title=clip().label.empty()?w.trackTitle(t):QString::fromStdString(clip().label);
        setObjectName("audioClipEditor");setWindowTitle("Audio clip  ·  "+title);
        setWindowFlag(Qt::WindowContextHelpButtonHint,false);setAttribute(Qt::WA_DeleteOnClose);
        auto* outer=column(this,12,10);
        auto* header=row(bar(outer,std::max(keyHeight,42)),0,8);
        auto* info=new QWidget;
        header->addWidget(info,1);
        auto* media=column(info,0,0);
        name=label(media,"",ink,15,true);
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        format=label(media,"",dim,11);
        format->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        auto* keys=new KeyBank("clipTransport");header->addWidget(keys);
        auto key=[&](G symbol,QString title,QString id,std::function<void()> action){
            auto* b=button(keys->keys,symbol,title,std::move(action),keyHeight,true);
            b->setFixedHeight(keyHeight);b->setObjectName(id);return b;
        };
        play=key(G::Play,"Preview clip • Before mixer effects","clipPlay",[this]{
            if(ownsPreview() || preparing)stopPreview();else preview();
        });
        play->setCheckable(true);
        stop=key(G::Stop,"Stop preview","clipStop",[this]{stopPreview();});
        loop=key(G::Loop,"Loop preview • Does not change the arrangement","clipRepeat",[this]{
            if(ownsPreview() || preparing)preview();
        });
        loop->setCheckable(true);
        connect(&w.pulse,&QTimer::timeout,this,[this]{updateHead();});
        connect(this,&QDialog::finished,this,[this]{stopPreview();});
        replace=new Cap("clipReplace","Replace…",keyHeight);header->addWidget(replace);
        connect(replace,&QPushButton::clicked,this,[this]{replaceSource();});
        scroll=new QScrollArea;scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto* content=new QWidget;scroll->setWidget(content);outer->addWidget(scroll,1);
        auto* box=column(content,0,10);
        wave=new Trim(draft,w.prefs.touch);box->addWidget(wave,1);
        wave->change=[this](int a,int b){trim(a,b);};
        auto* panel=new QWidget;box->addWidget(panel);
        fields=new QGridLayout(panel);fields->setContentsMargins(0,0,0,0);fields->setSpacing(9);
        first=decimal();end=decimal();
        field(first,"clipStart","Start");field(end,"clipEnd","End");
        for(auto* marker:{first,end}){
            marker->setDecimals(6);marker->setSuffix(" s");marker->setSingleStep(.001);
        }
        const auto frame=[this](double value){return int(std::lround(value*draft.data->rate));};
        connect(first,&QDoubleSpinBox::valueChanged,this,[this,frame](double v){trim(frame(v),draft.end());});
        connect(end,&QDoubleSpinBox::valueChanged,this,[this,frame](double v){trim(draft.first,frame(v));});
        count=new StepField<QSpinBox>;count->setRange(1,32);count->setSuffix(" ×");count->setValue(clip().repeats);
        count->setToolTip("Total plays, including the first pass.");field(count,"clipLoops","Plays");
        connect(count,&QSpinBox::valueChanged,this,[this](int v){clip().repeats=v;refresh();});
        pitch=decimal();pitch->setDecimals(2);pitch->setSingleStep(1);pitch->setSuffix(" st");
        field(pitch,"clipPitch","Pitch");
        connect(pitch,&QDoubleSpinBox::valueChanged,this,[this](double v){
            clip().cents=int(std::lround(v*100));refresh();
        });
        mode=new Selector;mode->addItems({"Stretch","Resample","Vocal"});
        mode->setCurrentIndex(int(clip().mode));field(mode,"clipMode","Mode");
        connect(mode,&QComboBox::currentIndexChanged,this,[this](int i){
            clip().mode=AudioMode(i);
            clip().formant=clip().mode==AudioMode::Vocal?int(std::lround(formant->value()*100)):0;
            refresh();
        });
        fit=new Selector;fit->addItems({"Original","Source BPM","Beats","Seconds"});
        fit->setCurrentIndex(int(clip().fit));field(fit,"clipFit","Fit");
        connect(fit,&QComboBox::currentIndexChanged,this,[this](int i){setFit(AudioFit(i));});
        amount=decimal();amountLabel=field(amount,"clipAmount","Duration");
        connect(amount,&QDoubleSpinBox::valueChanged,this,[this](double value){
            const int scale=clip().fit==AudioFit::Beats?PPQ:clip().fit==AudioFit::SourceBpm?100:1000;
            clip().amount=int(std::lround(value*scale));refresh();
        });
        sampler=new QWidget;
        auto* choices=row(sampler,0,3);
        field(sampler,"clipSampler","Create sampler");
        for(bool whole:{false,true}){
            auto* create=new Cap(whole?"clipSampleAll":"clipSampleCut",whole?"Full WAV":"Selection",keyHeight);
            create->setMinimumWidth(0);create->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            create->setAccessibleName(whole?"Create sampler from entire WAV":"Create sampler from trimmed selection");
            create->setToolTip(create->accessibleName()+". Apply edits and open a new track sharing this source.");
            choices->addWidget(create,1);
            connect(create,&QPushButton::clicked,this,[this,whole]{commitDraft(true,whole);});
        }
        sampler->setToolTip(w.freeTrack()<0?"All tracks in use. Remove a track before creating a sampler.":"");
        vocal=new QWidget;box->addWidget(vocal);
        auto* tone=row(vocal,0,9);
        formant=decimal();formant->setObjectName("clipFormant");formant->setAccessibleName("Formant");
        formant->setFixedSize(114,keyHeight);formant->setDecimals(2);formant->setSuffix(" st");
        formant->setRange(-12,12);formant->setValue(clip().formant/100.);
        label(tone,"Formant",dim,12,true)->setBuddy(formant);tone->addWidget(formant);
        auto* help=label(tone,"0 st keeps the source vowel colour.",dim,12);
        help->setWordWrap(true);help->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        tone->setStretch(2,1);
        connect(formant,&QDoubleSpinBox::valueChanged,this,[this](double v){
            clip().formant=int(std::lround(v*100));refresh();
        });
        auto* footer=row(bar(outer,keyHeight),0,8);
        status=label(footer,"",sea,12,true);status->setObjectName("clipSummary");
        status->setWordWrap(true);status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        footer->setStretch(0,1);
        auto* cancel=new Cap("clipCancel","Cancel",keyHeight);footer->addWidget(cancel);
        apply=new Cap("clipApply","Apply",keyHeight);apply->setDefault(true);footer->addWidget(apply);
        connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
        connect(apply,&QPushButton::clicked,this,[this]{commitDraft();});
        // QScrollArea may reveal only a spin box's input-method cursor.
        // On small displays keep the complete target (including arrows) in view.
        connect(qApp,&QApplication::focusChanged,this,[this](QWidget*,QWidget* target){
            if(!target || !scroll->widget()->isAncestorOf(target))return;
            const auto pt=target->mapTo(scroll->widget(),target->rect().center());
            scroll->ensureVisible(pt.x(),pt.y(),0,target->height()/2+4);
        });
        sourceDetails(title);setFit(clip().fit);positionFields();
        setMinimumSize(346,276);
        const auto available=screen()->availableGeometry().size()-QSize(24,56);
        resize(QSize(711,w.prefs.touch?453:418).boundedTo(available));
    }
};
}
void editAudioClip(Window& w,int track,int index){
    if(track<0 || track>=MaxTracks || index<0 || index>=w.song.tracks[track].audioCount())return;
    w.select(track,0);
    const auto& data=w.song.tracks[track].audioAt(index).data;
    if(data->source.missing){locateRecording(w,data);return;}
    auto* editor=new ClipEditor(w,track,index);editor->open();
}
}
