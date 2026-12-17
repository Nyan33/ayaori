// SPDX-License-Identifier: GPL-3.0-only
#include "startup.hpp"
#include "samples.hpp"
#include <QApplication>
#include <QAudioSink>
#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFutureWatcher>
#include <QMediaDevices>
#include <QLoggingCategory>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScreen>
#include <QStyle>
#include <QVariantAnimation>
#include <QtConcurrentRun>
#include <algorithm>
#include <cmath>
#include <cstring>

Q_LOGGING_CATEGORY(jingleLog,"ayaori.startup.audio",QtWarningMsg)

namespace ui {
namespace {
struct JinglePlayback final : QObject {
    QBuffer buffer;
    // Member order ensures QAudioSink dies while the QIODevice is alive.
    QAudioSink sink;
    JinglePlayback(const QAudioDevice& device,const QAudioFormat& format,QObject* owner)
        :QObject(owner),sink(device,format){}
};
constexpr int W=1440,H=810;
QString art(const char* item){return QStringLiteral(":/startup/")+QString::fromLatin1(item);}
QString fontFamily(const char* file,const QString& fallback){
    const auto families=QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(art(file)));
    return families.isEmpty()?fallback:families.first();
}
qreal smooth(qreal t,qreal from,qreal to){
    const auto x=std::clamp((t-from)/(to-from),qreal(0),qreal(1));
    return x*x*(3-2*x);
}
qreal settle(qreal t,qreal from,qreal to){
    const auto u=std::clamp((t-from)/(to-from),qreal(0),qreal(1))-1;
    return 1+2.36*u*u*u+1.36*u*u;
}
QFont face(const QString& family,int px,bool bold=false,int tracking=0){
    QFont f(family);
    f.setPixelSize(px);f.setWeight(bold?QFont::Bold:QFont::Normal);
    f.setLetterSpacing(QFont::AbsoluteSpacing,tracking);
    return f;
}
std::filesystem::path audioPath(const QString& path){
#ifdef _WIN32
    return std::filesystem::path(path.toStdWString());
#else
    return std::filesystem::path(path.toUtf8().constData());
#endif
}
}

QRect setupMarkRect(QSize size){
    return size.width()<730?QRect(9,5,48,48):QRect(18,13,64,64);
}
void drawStartupCard(QPainter& p,QSize size,const QPixmap& card,qreal travel){
    if(card.isNull() || size.isEmpty())return;
    const auto crop=QRectF(card.rect()).adjusted(53*travel,51*travel,-53*travel,-51*travel);
    // Cover the available desktop without stretching the grain or bevels.
    QRectF source(QPointF(),QSizeF(size).scaled(crop.size(),Qt::KeepAspectRatio));
    source.moveCenter(crop.center());
    p.drawPixmap(QRectF(QPointF(),QSizeF(size)),card,source);
}

StartupSplash::StartupSplash(bool reducedMotion)
    :QWidget(nullptr,Qt::SplashScreen|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus),
     card(art("card.png")),base(art("A-Base.png")),shuttle(art("A-Shuttle.png")),
     warp(art("A-Warp.png")),weft(art("A-Weft.png")),light(art("A-Light.png")),
     manrope(fontFamily("Manrope_700Bold.ttf",QApplication::font().family())),
     mono(fontFamily("DMMono_400Regular.ttf",QFontDatabase::systemFont(QFontDatabase::FixedFont).family())),
     reduced(reducedMotion) {
    QFontDatabase::addApplicationFont(art("Manrope_400Regular.ttf"));
    setObjectName("startupSplash");setAccessibleName("Ayaori Studio startup");
    setWindowTitle("Ayaori Studio");
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAttribute(Qt::WA_OpaquePaintEvent);
    const auto screen=QApplication::primaryScreen()->availableGeometry();
    QSize size(720,405);size.scale(size.boundedTo(screen.size()*0.92),Qt::KeepAspectRatio);
    resize(size);move(screen.center()-rect().center());
    if(!light.isNull()){
        darkLight=light.copy();QPainter p(&darkLight);
        p.setCompositionMode(QPainter::CompositionMode_SourceAtop);
        p.fillRect(darkLight.rect(),QColor(27,17,12,214));
    }
    clock.start();
    if(!reduced){
        animation.setInterval(16);
        connect(&animation,&QTimer::timeout,this,[this]{
            if(clock.elapsed()>=1550)animation.stop();
            update();
        });
        animation.start();
    }
}

void StartupSplash::advance(StartupStage next,bool openProject){
    switch(next){
    case StartupStage::Preferences:label="Reading preferences";progress=0.;break;
    case StartupStage::Workspace:label="Starting Studio";progress=openProject?1./3:1./2;break;
    case StartupStage::Project:label="Opening project";progress=2./3;break;
    }
    setAccessibleDescription(label);
    qCDebug(jingleLog)<<"Startup stage:"<<label;
    // Present the next real work item before synchronous Qt construction or
    // file loading. Do not pump unrelated events or impose a minimum lifetime.
    repaint();
}

void StartupSplash::intoSetup(const QRect& screen,std::function<void()> finished){
    animation.stop();
    progress=1;
    label="Studio ready";
    setAccessibleDescription(label);
    if(reduced){finished();return;}
    const QRect start=geometry();
    auto* transition=new QVariantAnimation(this);
    transition->setDuration(690);
    transition->setStartValue(0.);
    transition->setEndValue(1.);
    connect(transition,&QVariantAnimation::valueChanged,this,[this,start,screen](const QVariant& v){
        const auto t=v.toReal();
        expansion=t;
        const auto k=smooth(t,.25,1.);
        const auto at=[k](int a,int b){return qRound(a+(b-a)*k);};
        setGeometry(at(start.x(),screen.x()),at(start.y(),screen.y()),
                    at(start.width(),screen.width()),at(start.height(),screen.height()));
        update();
    });
    connect(transition,&QVariantAnimation::finished,this,std::move(finished));
    transition->start(QAbstractAnimation::DeleteWhenStopped);
}

void StartupSplash::paintEvent(QPaintEvent*){
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform|QPainter::TextAntialiasing);
    if(width()<=0 || height()<=0)return;
    const auto travel=smooth(expansion,.25,1.);
    p.fillRect(rect(),QColor("#0c0e11"));
    drawStartupCard(p,size(),card,travel);
    // Qt reports logical pixels. A single scale keeps the emblem circular
    // and the wordmark centered on the same 16:9 artboard at fractional DPI.
    const auto scale=std::min(qreal(width())/W,qreal(height())/H);
    const QPointF origin((width()-W*scale)*.5,(height()-H*scale)*.5);
    p.translate(origin);
    p.scale(scale,scale);
    const auto t=reduced?1.55:std::max(clock.elapsed()*.001,expansion*1.55);
    const auto rise=settle(t,0,.72),lit=smooth(t,.72,1.34);
    const auto impact=std::exp(-std::pow((t-1.34)/.23,2.0));
    p.save();
    const QRectF dock=setupMarkRect(size());
    const auto endpoint=(dock.center()-origin)/scale;
    const auto x=371*(1-travel)+endpoint.x()*travel;
    const auto y=(336+28*(rise-1))*(1-travel)+endpoint.y()*travel;
    p.translate(x,y);p.rotate((rise-1)*3.2*(1-travel));
    const auto zoom=(465./640)*(1.12-rise*.12)*(1-travel)+dock.width()/scale/640*travel;
    p.scale(zoom,zoom);
    p.translate(-320,-320);
    p.drawPixmap(0,0,base);p.drawPixmap(0,0,darkLight);
    auto blade=[&](const QPixmap& image,qreal delay,qreal x,qreal y){
        const auto u=settle(t,delay,delay+.64);
        p.save();
        // Keep the part recognizable even when the real startup takes only a
        // frame. The brief motion is decorative, not a progress animation.
        p.setOpacity(.34+.66*smooth(t,delay,delay+.22));
        p.translate(320+x*(1-u),262+y*(1-u));p.rotate(-13*(1-u));
        p.scale(1.09-.09*u,1.09-.09*u);p.translate(-320,-262);
        p.drawPixmap(0,0,image);
        p.restore();
    };
    blade(shuttle,.06,-113,23);blade(warp,.225,28,-108);blade(weft,.39,103,71);
    if(lit>0){
        p.save();p.setClipRect(QRectF(237,200,27+123*lit,146));
        p.drawPixmap(0,0,light);
        p.setOpacity(.10+.35*impact);
        p.setCompositionMode(QPainter::CompositionMode_Plus);p.drawPixmap(0,0,light);p.restore();
        QRadialGradient halo(QPointF(270+50*lit,258),94+38*impact);
        halo.setColorAt(0,QColor(255,131,34,int(lit*(65+80*impact))));
        halo.setColorAt(1,QColor(255,66,8,0));
        p.setCompositionMode(QPainter::CompositionMode_Screen);
        p.fillRect(QRect(136,115,322,290),halo);
    }
    p.restore();
    // Finish fading the title before the native window begins to expand.
    // Otherwise an asymmetric work area makes it slide underneath the logo.
    if(expansion>=.25)return;
    p.setOpacity(1-smooth(expansion,0,.25));
    QPainterPath name;
    name.setFillRule(Qt::WindingFill);
    name.addText(690,359,face(manrope,166,true,-8),"Ayaori");
    p.fillPath(name.translated(0,4),QColor("#111417"));
    QLinearGradient chrome(0,245,0,397);
    chrome.setColorAt(0,QColor("#fafaf8"));chrome.setColorAt(.56,QColor("#edeff0"));chrome.setColorAt(1,QColor("#bec4cb"));
    p.fillPath(name,chrome);
    p.setPen(QColor("#b1bac8"));p.setFont(face(manrope,34,true,12));p.drawText(703,452,"STUDIO");
    p.setOpacity(1-smooth(expansion,0,.25));
    auto bar=[&](QRectF bounds,int radius,const QBrush& brush){p.setPen(Qt::NoPen);p.setBrush(brush);p.drawRoundedRect(bounds,radius,radius);};
    bar(QRectF(116,625,1208,15),7,QColor("#525962"));
    bar(QRectF(116,624,1208,15),7,QColor("#0c0d0f"));
    bar(QRectF(118,627,1204,8),4,QColor("#30353b"));
    if(progress>0){
        QLinearGradient amber(118,0,1322,0);
        amber.setColorAt(0,QColor("#df6e28"));amber.setColorAt(.4,QColor("#fe8c38"));amber.setColorAt(1,QColor("#ffba62"));
        bar(QRectF(118,627,1204*progress,8),4,QBrush(amber));
    }
    p.setFont(face(manrope,31));p.setPen(QColor("#d3d8de"));p.drawText(118,700,label);
    p.setFont(face(mono,26));p.setPen(QColor("#abb4bd"));
    const auto version=QStringLiteral("v")+QCoreApplication::applicationVersion();
    p.drawText(1322-p.fontMetrics().horizontalAdvance(version),700,version);
}

StartupJingle::StartupJingle(QObject* parent):QObject(parent){}
void StartupJingle::start(const Preferences& options){
    if(started)return;
    started=true;
    const auto platform=QApplication::platformName();
    if(!options.startupSound || qEnvironmentVariableIsSet("AYAORI_NO_STARTUP_SOUND")
       || platform=="offscreen" || platform=="minimal"){qCDebug(jingleLog)<<"Startup sound disabled";return;}
    const auto path=options.startupWav.isEmpty()
        ?QCoreApplication::applicationDirPath()+"/resources/startup/Ayaori-Spark-Soft-Tail.wav":options.startupWav;
    auto* job=new QFutureWatcher<ayaori::SamplePtr>(this);
    connect(job,&QFutureWatcherBase::finished,this,[this,job,id=options.outputId]{
        const auto sample=job->result();job->deleteLater();
        if(!sample || !sample->valid()){qCDebug(jingleLog)<<"Startup sound unavailable";return;}
        auto device=QMediaDevices::defaultAudioOutput();
        if(!id.isEmpty()){
            device=QAudioDevice{};
            for(const auto& candidate:QMediaDevices::audioOutputs())
                if(candidate.id()==id){device=candidate;break;}
        }
        if(device.isNull()){qCDebug(jingleLog)<<"No startup audio output";return;}
        QAudioFormat f;
        f.setSampleRate(sample->rate);f.setChannelCount(sample->channels);f.setSampleFormat(QAudioFormat::Int16);
        if(!device.isFormatSupported(f))f.setSampleFormat(QAudioFormat::Float);
        if(!device.isFormatSupported(f))return;
        auto* playback=new JinglePlayback(device,f,this);
        auto* buffer=&playback->buffer;
        if(f.sampleFormat()==QAudioFormat::Float){
            QByteArray bytes(qsizetype(sample->pcm.size()*sizeof(float)),Qt::Uninitialized);
            for(size_t i=0;i<sample->pcm.size();++i){
                const float value=sample->pcm[i]/32768.f;
                std::memcpy(bytes.data()+i*sizeof(value),&value,sizeof(value));
            }
            buffer->setData(std::move(bytes));
        }else buffer->setData(QByteArray(reinterpret_cast<const char*>(sample->pcm.data()),
                                         qsizetype(sample->pcm.size()*sizeof(std::int16_t))));
        buffer->open(QIODevice::ReadOnly);
        auto* sink=&playback->sink;
        connect(sink,&QAudioSink::stateChanged,playback,[=](QAudio::State state){
            if(state==QAudio::IdleState || state==QAudio::StoppedState)playback->deleteLater();
        },Qt::QueuedConnection);
        sink->start(buffer);
        qCDebug(jingleLog)<<"Startup WAV output:"<<sink->state()<<"; frames:"<<sample->frames();
        if(sink->state()==QAudio::StoppedState)playback->deleteLater();
    });
    job->setFuture(QtConcurrent::run([path]() noexcept->ayaori::SamplePtr {
        try{
            const QFileInfo file(path);
            if(!file.isAbsolute() || !file.isFile())return {};
            return ayaori::readWav(audioPath(path));
        }catch(...){return {};}
    }));
}
}
