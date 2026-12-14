// SPDX-License-Identifier: GPL-3.0-only
#include "audio_source.hpp"
#include "controls.hpp"
#include "../studies.hpp"
#include "../../../project.hpp"
#include <QApplication>
#include <QAudioDevice>
#include <QAudioSink>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QMainWindow>
#include <QMediaDevices>
#include <QMenuBar>
#include <QMessageBox>
#include <QSlider>
#include <QTemporaryDir>
#include <QTimer>
#include <QVBoxLayout>
#include <chrono>
#include <future>
#include <iostream>

using namespace ayaori;
using namespace ayaori::devices;
using namespace ayaori::devices::ui;

namespace {
std::filesystem::path native(const QString& path) {
#ifdef _WIN32
    return path.toStdWString();
#else
    return path.toStdString();
#endif
}

struct Route {
    QAudioDevice device;
    QAudioFormat format;
    explicit Route(bool offline) {
        if (offline) return;
        auto out = QMediaDevices::defaultAudioOutput();
        if (out.isNull()) return;
        for (auto hz : {48000,44100}) {
            for (auto mode : {QAudioFormat::Int16,QAudioFormat::Float}) {
                QAudioFormat f;
                f.setSampleRate(hz);
                f.setChannelCount(2);
                f.setSampleFormat(mode);
                if (out.isFormatSupported(f)) {
                    format=f; device=out; return;
                }
            }
        }
    }
};

class Lab final : public QMainWindow {
    History history;
    Song clean;
    QString current;
    DeviceRack* rack = new DeviceRack;
    Button* playButton{};
    Button* stopButton{};
    std::array<Button*,Master+1> buses{};
    QComboBox* busMenu{};
    QLabel* position{};
    QLabel* status{};
    QSlider* timeline{};
    QAction *undo{}, *redo{}, *bounce{};
    std::future<void> rendering;
    const int rate;
    AudioSource source;
    std::unique_ptr<QAudioSink> sink;
    QTimer timer;
    bool available=false;
    const bool offline;

    void refreshTitle() {
        const auto title=current.isEmpty() ? QString("Untitled") : QFileInfo(current).fileName();
        setWindowTitle(title+"[*] · Device rack");
        setWindowModified(history.song!=clean);
        undo->setEnabled(history.canUndo());
        redo->setEnabled(history.canRedo());
    }
    void publish() {
        timeline->setRange(0,std::max(history.song.endTick(),history.song.cycle.end)-1);
        source.transport.publish(history.song);
        refreshTitle();
    }
    void refresh() {
        if (rendering.valid() && rendering.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            try { finishExport(); }
            catch (const std::exception& e) { warning("Could not export WAV",e); }
        }
        source.transport.collect();
        rack->setMeters(source.transport.meters());
        int tick=source.transport.tick();
        if (!timeline->isSliderDown()) timeline->setValue(tick);
        const auto address=history.song.meter.position(tick);
        position->setText(QString("%1.%2.%3").arg(address.bar,2,10,QChar('0'))
                          .arg(address.beat).arg(address.part,3,10,QChar('0')));
        rack->setPlayhead(tick);
        playButton->light(source.transport.playing());
    }
    void choose(int bus) {
        const auto row=busMenu->findData(bus);
        if (row<0) return;
        busMenu->setCurrentIndex(row);
        rack->selectBus(bus);
        for (int i=0;i<=Master;++i) buses[i]->light(false,i==bus);
    }
    void channels(const Song& song) {
        // Keep the four-button lab layout for the bundled studies. A larger
        // session gets a proper selector, never seventeen compressed tabs.
        busMenu->clear();
        for (int i=0;i<=Master;++i) {
            QString title=busNames[i];
            if (i<Master) {
                const auto& channel=song.tracks[i];
                if (!channel.active) continue;
                if (!channel.name.empty()) title=QString::fromStdString(channel.name);
            }
            busMenu->addItem(title,i);
            buses[i]->setText(QFontMetrics(type(13,QFont::Medium)).elidedText(title,Qt::ElideRight,111));
            buses[i]->setAccessibleName(title);
        }
        const bool compact=busMenu->count()>4;
        for (int i=0;i<=Master;++i) buses[i]->setVisible(!compact && busMenu->findData(i)>=0);
        busMenu->setVisible(compact);
        choose(busMenu->findData(rack->selectedBus())<0?Master:rack->selectedBus());
    }
    void setAudioAvailable(bool ok) {
        available=ok;
        playButton->setEnabled(ok);
        stopButton->setEnabled(ok);
        timeline->setEnabled(ok);
        if (!ok) {
            source.transport.stop();
            rack->setAudition({});
            status->setText("No output");
            status->setToolTip("No compatible stereo output. You can still edit and export WAV.");
            return;
        }
        rack->setAudition([this](int bus,int key,int velocity) {
            source.transport.hit(history.song,bus,key,velocity);
        });
        status->setText(offline ? "Offline" : QString::number(rate/1000.,'g',3)+" kHz");
    }
    void install(Song next, QString file = {}) {
        source.transport.stop();
        rack->setSession(nullptr,{});
        history=History{};
        clean=history.song=std::move(next);
        current=std::move(file);
        channels(history.song);
        rack->setSession(&history,[this]{publish();});
        publish();
    }
    bool confirm() {
        if (history.song==clean) return true;
        auto result=QMessageBox::question(this,"Keep changes?","Save the current project first?",
                QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
        if (result==QMessageBox::Save) return save(false);
        return result==QMessageBox::Discard;
    }
    void warning(const QString& title, const std::exception& error) {
        QMessageBox::warning(this,title,QString::fromUtf8(error.what()));
    }
    QString destination(bool audio) {
        auto ext=audio ? QString("wav") : QString("ayaori");
        QFileDialog dialog(this,audio ? "Export WAV" : "Save project");
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix(ext);
        dialog.setNameFilter(audio ? "Stereo WAV (*.wav)" : "Ayaori project (*.ayaori)");
        auto name=current.isEmpty() ? QString("Untitled") : QFileInfo(current).completeBaseName();
        dialog.selectFile(name+"."+ext);
        if (dialog.exec()!=QDialog::Accepted || dialog.selectedFiles().isEmpty()) return {};
        auto file=dialog.selectedFiles().front();
        if (!file.endsWith("."+ext,Qt::CaseInsensitive)) {
            QMessageBox::warning(this,"Check extension","Choose a ."+ext+" file.");
            return {};
        }
        return file;
    }
    bool save(bool saveAs) {
        auto path=saveAs || current.isEmpty() ? destination(false) : current;
        if (path.isEmpty()) return false;
        try { saveTo(path); return true; }
        catch (const std::exception& e) { warning("Could not save project",e); return false; }
    }
    void menus() {
        auto* file=menuBar()->addMenu("&File");
        file->addAction("Open…",QKeySequence::Open,this,[this] {
            auto path=QFileDialog::getOpenFileName(this,"Open project",{},"Ayaori project (*.ayaori)");
            if (!path.isEmpty() && confirm()) {
                try { loadFrom(path); }
                catch (const std::exception& e) { warning("Could not open project",e); }
            }
        });
        file->addAction("Load Thread Studies",this,[this]{if (confirm()) install(studies());});
        file->addSeparator();
        file->addAction("Save",QKeySequence::Save,this,[this]{save(false);});
        file->addAction("Save As…",QKeySequence::SaveAs,this,[this]{save(true);});
        bounce=file->addAction("Export WAV…",QKeySequence("Ctrl+Shift+R"),this,[this] {
            auto path=destination(true);
            if (path.isEmpty()) return;
            try { exportTo(path); }
            catch (const std::exception& e) { warning("Could not export WAV",e); }
        });
        auto* edit=menuBar()->addMenu("&Edit");
        undo=edit->addAction("Undo",QKeySequence::Undo,this,[this] {
            if (history.undo()) {rack->refresh();publish();}
        });
        redo=edit->addAction("Redo",QKeySequence::Redo,this,[this] {
            if (history.redo()) {rack->refresh();publish();}
        });
        auto* toggle=new QAction(this);
        toggle->setShortcut(QKeySequence(Qt::Key_Space));
        connect(toggle,&QAction::triggered,this,[this]{
            if (source.transport.playing()) stopButton->click();
            else playButton->click();
        });
        addAction(toggle);
    }
    void controls() {
        auto* centre=new QWidget;
        auto* layout=new QVBoxLayout(centre);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(0);
        auto* row=new QHBoxLayout;
        row->setSpacing(3);
        row->setContentsMargins(6,1,10,1);
        playButton=new Button("Play",Button::Audition);
        stopButton=new Button("Stop and rewind",Button::Stop);
        connect(playButton,&Button::clicked,this,[this]{source.transport.play();refresh();});
        connect(stopButton,&Button::clicked,this,[this]{source.transport.stop();refresh();});
        row->addWidget(playButton);
        row->addWidget(stopButton);
        position=new QLabel("01.1.000");
        position->setFont(type(13,QFont::Medium,true));
        position->setMinimumWidth(76);
        row->addWidget(position);
        timeline=new QSlider(Qt::Horizontal);
        timeline->setAccessibleName("Song position");
        timeline->setRange(0,history.song.endTick()-1);
        timeline->setPageStep(PPQ);
        timeline->setSingleStep(Step);
        connect(timeline,&QSlider::sliderMoved,this,[this](int v){source.transport.jump(v);});
        connect(timeline,&QSlider::actionTriggered,this,[this](int action){
            if (action!=QAbstractSlider::SliderMove) source.transport.jump(timeline->sliderPosition());
        });
        row->addWidget(timeline,1);
        status=new QLabel;
        status->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
        status->setFont(type(12));
        status->setMinimumWidth(74);
        row->addWidget(status);
        layout->addLayout(row);
        auto* busLayout=new QHBoxLayout;
        busLayout->setSpacing(2);
        busLayout->setContentsMargins(8,1,8,7);
        for (int i=0;i<=Master;++i) {
            buses[i]=new Button(busNames[i],Button::Key);
            busLayout->addWidget(buses[i]);
            connect(buses[i],&Button::clicked,this,[this,i]{choose(i);});
        }
        busMenu=new QComboBox;
        busMenu->setAccessibleName("Device channel");
        busMenu->setMinimumHeight(36);
        busMenu->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        busMenu->setStyleSheet("QComboBox {background:#24282e;color:#eef0f3;padding:6px;}");
        connect(busMenu,&QComboBox::activated,this,[this](int i){choose(busMenu->itemData(i).toInt());});
        busLayout->addWidget(busMenu,1);
        layout->addLayout(busLayout);
        layout->addWidget(rack,1);
        setCentralWidget(centre);
    }
    void closeEvent(QCloseEvent* event) override {
        if (rendering.valid()) {
            event->ignore();
            QMessageBox::information(this,"Exporting WAV","Please wait for the export to finish.");
            return;
        }
        if (confirm()) event->accept(); else event->ignore();
    }
public:
    explicit Lab(const Route& route, bool silent)
        : rate(route.device.isNull() ? Rate : route.format.sampleRate()),
          source(rate,route.format.sampleFormat()), offline(silent) {
        setStyleSheet("QMainWindow,QMenuBar,QMenu{background:#191c20;color:#eef0f3;}"
                      "QMenuBar::item:selected,QMenu::item:selected{background:#434143;color:#ffb85a;}"
                      "QMenu::item:disabled{color:#717680;}"
                      "QLabel{color:#dfe3e9;}"
                      "QSlider::groove:horizontal{height:4px;background:#424850;}"
                      "QSlider::sub-page:horizontal{background:#ffb85a;}"
                      "QSlider::handle:horizontal{width:9px;margin:-5px 0;background:#ffb85a;}");
        menus();
        controls();
        rack->setSampleRate(rate);
        rack->setPreview([this]{source.transport.publish(history.song);});
        install(studies());
        choose(2);
        if (!route.device.isNull()) {
            sink=std::make_unique<QAudioSink>(route.device,route.format);
            status->setToolTip(route.device.description());
            sink->setBufferSize(route.format.bytesForFrames(2048));
            connect(sink.get(),&QAudioSink::stateChanged,this,[this](QAudio::State state) {
                if (state==QAudio::StoppedState && sink && sink->error()!=QAudio::NoError)
                    setAudioAvailable(false);
            });
            sink->start(&source);
        }
        setAudioAvailable(offline || (sink && sink->state()!=QAudio::StoppedState));
        connect(&timer,&QTimer::timeout,this,[this]{refresh();});
        if (!offline) timer.start(33);
        resize(620,846);
    }
    ~Lab() override {
        timer.stop();
        if (sink) { sink->disconnect(this); sink->reset(); sink.reset(); }
        rack->setPreview({});
        rack->setSession(nullptr,{});
    }
    void loadFrom(const QString& file) {
        int schema=0;
        auto song=readSong(native(file),&schema);
        // Keep older projects intact until Save As is explicitly chosen.
        install(std::move(song),schema==6 ? file : QString{});
    }
    void saveTo(const QString& file) {
        saveSong(history.song,native(file));
        clean=history.song;
        current=file;
        refreshTitle();
    }
    void exportTo(const QString& file) {
        if (rendering.valid()) throw std::runtime_error("An export is already running");
        rendering=std::async(std::launch::async,[song=history.song,hz=rate,path=native(file)] {
            writeWav(compile(song,hz),path);
        });
        bounce->setEnabled(false);
        bounce->setText("Exporting WAV…");
    }
    void finishExport() {
        bounce->setText("Export WAV…");
        bounce->setEnabled(true);
        rendering.get();
    }
    void smoke(const QDir& dir);
    void inserts(const QDir& dir,const QString& path);
    void monitor(const QDir& dir);
};

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void Lab::smoke(const QDir& dir) {
    auto project=dir.filePath("Rack-session.ayaori");
    auto wav=dir.filePath("Rack-render.wav");
    auto photo=dir.filePath("Rack.png");
    require(!QFile::exists(project) && !QFile::exists(wav) && !QFile::exists(photo),
            "Use an empty output folder");
    QApplication::processEvents();
    auto click=[&](const QString& name){
        auto* button=rack->findChild<QAbstractButton*>(name);
        require(button && button->isVisible() && button->isEnabled(),"Missing rack button");
        button->click();
        QApplication::processEvents();
    };
    click("previousPreset");
    require(history.song.rack.instruments[2].program==0,"SF2 selection");
    undo->trigger();
    require(history.song==clean,"Undo");
    redo->trigger();
    rack->showDevice(Page::Delay); QApplication::processEvents();
    click("pingPong");
    require(!history.song.rack.bus[2].firstOf<Delay>().pingPong,"Delay edit");
    saveTo(project);
    const auto expected=history.song;
    install(studies());
    loadFrom(project);
    rack->showDevice(Page::Delay);
    require(history.song==expected && !history.canUndo(),"Reload");
    exportTo(wav);
    require(!bounce->isEnabled(),"Export in progress");
    // Editing the live song does not mutate the snapshot on the WAV worker.
    click("pingPong");
    undo->trigger();
    if (rendering.valid()) finishExport();
    require(history.song==expected && bounce->isEnabled(),"Export state");
    QFile file(wav);
    require(file.open(QIODevice::ReadOnly) && file.seek(44),"WAV data");
    playButton->click();
    require(source.transport.playing(),"Play button");
    QByteArray data(4097,Qt::Uninitialized);
    qint64 total=0;
    while (!file.atEnd()) {
        auto reference=file.read(data.size());
        require(!reference.isEmpty() && source.read(data.data(),reference.size())==reference.size(),
                "Audio source read");
        require(!std::memcmp(data.constData(),reference.constData(),size_t(reference.size())),
                "Playback and exported samples differ");
        total+=reference.size();
        if (total%(data.size()*6)==0) refresh();
        if (total==data.size()*90) {
            buses[Master]->click();
            rack->showDevice(Page::Dynamics); QApplication::processEvents();
        }
        if (total==data.size()*380) {
            QApplication::processEvents();
            require(grab().save(photo),"Window capture");
        }
    }
    require(total==Rate*16*4 && QFile::exists(photo),"Expected stereo length");
    stopButton->click();
    require(source.read(data.data(),4096)==4096 && source.transport.tick()==0,"Stop button");
    std::cout << "Rack smoke: SF2 preset, undo/redo, delay, project save/reload; "
              << total/2 << " PCM samples same as WAV via non-aligned QIODevice reads\n";
}

void Lab::inserts(const QDir& dir,const QString& path) {
    auto project=dir.filePath("Ten-delays.ayaori");
    auto wav=dir.filePath("Ten-delays.wav");
    auto photo=dir.filePath("Ten-delays.png");
    require(!QFile::exists(project) && !QFile::exists(wav) && !QFile::exists(photo),
            "Use an empty output folder");
    loadFrom(path);
    auto& fx=history.song.rack.bus[1];
    require(fx.count==10 && fx.index(10)==7 && fx.get<Delay>(10).ms==164 &&
            fx.find(7) && !fx.find(7)->enabled() && fx.find(8) && fx.find(8)->mix==30,
            "Expected edited ten-delay input");
    saveTo(project);
    const auto expected=history.song;
    install(studies());
    loadFrom(project);
    require(history.song==expected && !history.canUndo(),"Reload ten inserts");
    resize(620,976);
    buses[1]->click();
    require(rack->selectInsert(10),"Select #10 in restored chain");
    auto* all=rack->findChild<QAbstractButton*>("fxView");
    require(all && all->isEnabled(),"Expand slots");
    all->click();
    QApplication::processEvents();
    require(rack->findChild<QWidget*>("delayTime")->isVisible(),"Delay inspector");
    exportTo(wav);
    finishExport();
    QFile file(wav);
    require(file.open(QIODevice::ReadOnly) && file.seek(44),"WAV data");
    playButton->click();
    require(source.transport.playing(),"Play button");
    QByteArray data(4097,Qt::Uninitialized);
    qint64 total=0;
    while (!file.atEnd()) {
        auto reference=file.read(data.size());
        require(!reference.isEmpty() && source.read(data.data(),reference.size())==reference.size(),
                "Audio source read");
        require(!std::memcmp(data.constData(),reference.constData(),size_t(reference.size())),
                "Playback and exported samples differ");
        total+=reference.size();
        if (total%(data.size()*6)==0) refresh();
        if (total==data.size()*380) {
            QApplication::processEvents();
            require(grab().save(photo),"Window capture");
        }
    }
    stopButton->click();
    require(total==Rate*16*4 && QFile::exists(photo),"Expected stereo length");
    // Match is not enough if both paths could be dry. Bypass in a copy,
    // quantize the reference, and check that the ten-slot rack changes it.
    auto without=expected;
    without.rack.bus[1]={};
    Stream bypass(without);
    require(file.seek(44),"Rewind");
    std::array<float,1024> scratch{};
    int changes=0,peak=0;
    for(int pos=0;pos<bypass.plan.frames;pos+=512) {
        auto n=std::min(512,bypass.plan.frames-pos);
        bypass.render(pos,n,scratch.data());
        auto ref=file.read(4*n);
        require(ref.size()==4*n,"Read WAV");
        for (int i=0;i<2*n;++i) {
            const int sample=int16_t(uint8_t(ref[2*i]) | (uint16_t(uint8_t(ref[2*i+1]))<<8));
            if (sample!=quantize(scratch[i])) ++changes;
            peak=std::max(peak,std::abs(sample));
        }
    }
    require(changes>Rate && peak>1000 && peak<32767,"Audible, unclipped effects");
    std::cout << "Ten-delay host: " << total/2 << " identical playback/WAV PCM samples, "
              << changes << " differ from bypass, peak " << peak << "/32767\n";
}

void Lab::monitor(const QDir& dir) {
    require(available && sink,"A compatible output device is required");
    auto wav=dir.filePath("Device-reference.wav");
    auto photo=dir.filePath("Device-output.png");
    require(!QFile::exists(wav) && !QFile::exists(photo),"Use an empty output folder");
    exportTo(wav);
    finishExport();
    buses[Master]->click();
    rack->showDevice(Page::Dynamics);
    playButton->click();
    QTimer::singleShot(3500,this,[this,photo] {
        const auto tick=source.transport.tick();
        std::cout << "Backend: " << status->toolTip().toStdString() << ", " << rate
                  << " Hz, buffer " << sink->bufferSize() << " bytes, transport tick " << tick
                  << ", processed " << sink->processedUSecs() << " us\n";
        const bool ok=available && tick>PPQ && grab().save(photo);
        stopButton->click();
        QCoreApplication::exit(ok ? 0 : 2);
    });
}
} // namespace

int main(int argc, char** argv) {
    QApplication app(argc,argv);
    app.setApplicationName("Ayaori Rack");
    const auto args=app.arguments();
    const auto arg=args.value(1);
    const bool inserts=arg=="--inserts-smoke";
    const bool smoke=arg=="--smoke" || inserts, monitor=arg=="--device-smoke";
    try {
        Lab window(Route{smoke},smoke);
        window.show();
        if (smoke || monitor) {
            QTemporaryDir temporary;
            require(temporary.isValid(),"Temporary directory");
            QDir out(args.value(2,temporary.path()));
            require(out.mkpath("."),"Output directory");
            if (inserts) {window.inserts(out,args.value(3)); return 0;}
            if (smoke) {window.smoke(out); return 0;}
            window.monitor(out);
            return app.exec();
        }
        if (!arg.isEmpty()) window.loadFrom(arg);
        return app.exec();
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        if (!smoke && !monitor) QMessageBox::warning(nullptr,"Device rack",QString::fromUtf8(e.what()));
        return 1;
    }
}
