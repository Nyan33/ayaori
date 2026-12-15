// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "startup.hpp"
#include <QApplication>
#include <QScreen>
#include <QStandardPaths>
#include <QStyle>
#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QtConcurrentRun>

Q_LOGGING_CATEGORY(launchLog,"ayaori.startup",QtWarningMsg)

namespace ui { int selectorSmoke(const QString& dir); int aySmoke(const QStringList& args); int ivorySmoke(const QStringList& args); int bankSmoke(const QStringList& args); int voiceSmoke(const QString& dir,const QString& pkg={},const QString& pin={}); int scaleSmoke(const QString& dir); int sessionSmoke(const QString& dir); int phraseSmoke(const QString& dir); int timelineSmoke(const QString& dir); int iconSmoke(const QString& dir); int startupSmoke(const QStringList& args); }
namespace ui { int controlSmoke(const QString& dir); }
namespace ui { int mixerSmoke(const QString& dir); }
namespace ui { int transportSmoke(const QString& dir); }

int main(int argc,char** argv){
    QApplication app(argc,argv);
    app.setOrganizationName("Ayaori");
    app.setApplicationName("Ayaori Studio");
    app.setApplicationVersion(AYAORI_VERSION);
    QIcon mark(":/studio/ayaori.png");
    mark.addFile(":/studio/ayaori-16.png",QSize(16,16));
    mark.addFile(":/studio/ayaori-32.png",QSize(32,32));
    app.setWindowIcon(mark);
    ui::style();
    auto args=app.arguments();
    if(args.value(1)=="--smoke-startup")return ui::startupSmoke(args);
    if(args.value(1)=="--smoke-ayplug")return ui::aySmoke(args);
    if(args.value(1)=="--smoke-bank")return ui::bankSmoke(args);
    if(args.value(1)=="--smoke-ivory")return ui::ivorySmoke(args);
#ifdef AYAORI_HAS_NOTE_SLIDES
    if(args.value(1)=="--smoke-slides")return ui::slidesSmoke(args.value(2));
#endif
    if(args.value(1)=="--smoke-icons")return ui::iconSmoke(args.value(2));
    if(args.value(1)=="--smoke-drop")return ui::playlistDropSmoke(args.value(2));
    if(args.value(1)=="--smoke-timeline")return ui::timelineSmoke(args.value(2));
    if(args.value(1)=="--smoke-piano-range")return ui::pianoRangeSmoke(args.value(2));
    if(args.value(1)=="--smoke-phrase")return ui::phraseSmoke(args.value(2));
    if(args.value(1)=="--smoke-neptunia")return ui::voiceSmoke(args.value(2),args.value(3),args.value(4));
    if(args.value(1)=="--smoke-session")return ui::sessionSmoke(args.value(2));
    if(args.value(1)=="--smoke-scale")return ui::scaleSmoke(args.value(2));
    if(args.value(1)=="--smoke-vst")return ui::vstSmoke(args.value(2),args.value(3),args.value(4));
    if(args.value(1)=="--smoke-transport")return ui::transportSmoke(args.value(2));
    if(args.value(1)=="--smoke-controls")return ui::controlSmoke(args.value(2));
    if(args.value(1)=="--smoke-mixer")return ui::mixerSmoke(args.value(2));
    if(args.value(1)=="--smoke-kinu")return ui::kinuSmoke(args.value(2));
    if(args.value(1)=="--smoke-library")return ui::librarySmoke(args.value(2));
    if(args.value(1)=="--smoke-selectors")return ui::selectorSmoke(args.value(2));
    if(args.value(1)=="--smoke-chrome")return ui::chromeSmoke(args.value(2));
    if(args.value(1)=="--smoke-fx-windows")return ui::fxWindowsSmoke(args.value(2));
    if(args.value(1)=="--smoke-fx")return ui::fxSmoke(args.value(2));
    if(args.value(1)=="--smoke")return ui::smoke(args.value(2));
    if(args.value(1).startsWith("--"))return 2;
    const auto settings=QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)+"/preferences.json";
    const auto projectFile=args.value(1);
    const bool opening=!projectFile.isEmpty();
    const bool reduce=qEnvironmentVariableIsSet("AYAORI_REDUCE_MOTION")
        || app.style()->styleHint(QStyle::SH_Widget_Animation_Duration)==0;
    QElapsedTimer launchTime;launchTime.start();
    auto splash=std::make_unique<ui::StartupSplash>(reduce);
    ui::StartupJingle jingle(&app);
    std::unique_ptr<ui::Window> window;
    splash->show();
    splash->advance(ui::StartupStage::Preferences,opening);
    auto showStudio=[&](const QString& error){
        auto& w=*window;
        QSize screen=app.primaryScreen()->availableSize();
        w.resize(QSize(1440,900).boundedTo(screen-QSize(48,72)));
        w.show();
        splash.reset();
        qCDebug(launchLog)<<"Studio shown in"<<launchTime.elapsed()<<"ms; opening requested:"<<opening<<"; opened:"<<(!w.file.isEmpty());
        if(!error.isEmpty())w.error(error);
    };
    QTimer::singleShot(0,&app,[&]{
        jingle.start(ui::readPreferences(settings));
        splash->advance(ui::StartupStage::Workspace,opening);
        window=std::make_unique<ui::Window>(false,settings);
        if(!opening){showStudio({});return;}
        splash->advance(ui::StartupStage::Project,true);
        // Parse and validate the user's startup document away from the GUI.
        // Widget construction and applying the result remain on the UI thread.
        using Opening=std::pair<std::shared_ptr<ayaori::Song>,QString>;
        auto* task=new QFutureWatcher<Opening>(&app);
        QObject::connect(task,&QFutureWatcherBase::finished,&app,[&,task]{
            auto [song,error]=task->result();
            task->deleteLater();
            if(song){
                try{window->load(std::move(*song),projectFile);}
                catch(const std::exception& e){error=QString::fromUtf8(e.what());}
            }
            showStudio(error);
        });
        task->setFuture(QtConcurrent::run([projectFile]() -> Opening {
            try{return {std::make_shared<ayaori::Song>(ayaori::readSong(ui::pathOf(projectFile))),{}};}
            catch(const std::exception& e){return {{},QString::fromUtf8(e.what())};}
        }));
    });
    return app.exec();
}
