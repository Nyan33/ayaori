// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <QAudioDevice>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMediaDevices>
#include <QPushButton>
#include <QTabWidget>
#include <QSaveFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <array>

namespace ui {
namespace {
constexpr int frameChoices[]={128,256,512,1024,2048,4096};
QCheckBox* option(QFormLayout* form,const QString& id,const QString& title,bool value){
    auto checkbox=new QCheckBox(title);checkbox->setObjectName(id);
    checkbox->setChecked(value);form->addRow(checkbox);return checkbox;
}
QSpinBox* number(QFormLayout* form,const QString& id,const QString& title,int lo,int hi,int value){
    auto b=new QSpinBox;b->setObjectName(id);b->setRange(lo,hi);b->setValue(value);
    form->addRow(title,b);return b;
}
QFormLayout* page(QTabWidget* pages,const QString& name){
    auto p=new QWidget;pages->addTab(p,name);
    auto form=new QFormLayout(p);
    form->setContentsMargins(18,18,18,18);form->setHorizontalSpacing(22);form->setVerticalSpacing(15);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    return form;
}
}
static QJsonObject preferencesObject(const QString& path) {
    QFile f(path);
    if(!f.open(QIODevice::ReadOnly)||f.size()>16384)return {};
    return QJsonDocument::fromJson(f.read(16384)).object();
}
Preferences readPreferences(const QString& path){
    Preferences defaults,p;
    if(path.isEmpty())return defaults;
    auto o=preferencesObject(path);
    if(o.value("version").toInt()!=1)return defaults;
    auto buffer=o.value("bufferFrames").toInt();
    if(std::find(std::begin(frameChoices),std::end(frameChoices),buffer)!=std::end(frameChoices))
        p.bufferFrames=buffer;
    auto bounded=[&](QString key,int lo,int hi,int fallback){
        int n=o.value(key).toInt(fallback);
        return n>=lo&&n<=hi?n:fallback;
    };
    p.velocity=bounded("velocity",1,127,defaults.velocity);
    p.snap=bounded("snap",0,3,defaults.snap);
    p.initialBpm=bounded("newBpm",60,200,defaults.initialBpm);
    p.ghosts=o.value("ghosts").toBool(defaults.ghosts);
    p.audition=o.value("audition").toBool(defaults.audition);
    p.hints=o.value("hints").toBool(defaults.hints);
    p.touch=o.value("touch").toBool(defaults.touch);
    auto id=o.value("outputId").toString().toLatin1();
    if(id.size()<=2048)p.outputId=QByteArray::fromBase64(id,QByteArray::AbortOnBase64DecodingErrors);
    return p;
}
bool writePreferences(const QString& path,const Preferences& p) {
    if(path.isEmpty())return false;
    if(QFileInfo::exists(path) && preferencesObject(path).value("version").toInt()!=1)return false;
    if(!QDir().mkpath(QFileInfo(path).absolutePath()))return false;
    QSaveFile f(path);
    if(!f.open(QIODevice::WriteOnly))return false;
    QJsonObject o{{"version",1},{"outputId",QString::fromLatin1(p.outputId.toBase64())},
                  {"bufferFrames",p.bufferFrames},{"velocity",p.velocity},{"snap",p.snap},
                  {"newBpm",p.initialBpm},{"ghosts",p.ghosts},{"audition",p.audition},{"hints",p.hints},{"touch",p.touch}};
    auto data=QJsonDocument(o).toJson();
    return f.write(data)==data.size()&&f.commit();
}
void Window::applyPreferences(const Preferences& options) {
    auto wasPlaying=sound.playing();
    bool changed=sound.configure(options.outputId,options.bufferFrames);
    bool densityChanged=options.touch!=prefs.touch;
    prefs=options;
    if(densityChanged)applyDensity();
    if(changed && wasPlaying && !sound.start())
        status->setText("The selected audio output is unavailable. Select another output in Preferences.");
    roll->ghost=prefs.ghosts;ghost->setChecked(prefs.ghosts);
    roll->step=1<<prefs.snap;gridSnap->setCurrentIndex(prefs.snap);
    roll->velocity=prefs.velocity;
    status->setVisible(prefs.hints);
    sync();
}
void Window::settings(){
    QDialog d(this);d.setObjectName("preferences");d.setWindowTitle("Preferences");
    auto box=column(&d,16,14);
    auto pages=new QTabWidget;box->addWidget(pages);
    auto audio=page(pages,"Audio");
    auto device=new QComboBox;device->setObjectName("output");
    device->addItem("System default",QByteArray());
    if(!testing)for(const auto& item:QMediaDevices::audioOutputs())
        device->addItem(item.description(),item.id());
    if(device->findData(prefs.outputId)<0 && !prefs.outputId.isEmpty())
        device->addItem("Previously selected device (offline)",prefs.outputId);
    device->setCurrentIndex(std::max(0,device->findData(prefs.outputId)));
    audio->addRow("Output",device);
    auto frames=new QComboBox;frames->setObjectName("buffer");
    for(auto count:frameChoices)frames->addItem(QString::number(count)+" frames",count);
    frames->setCurrentIndex(frames->findData(prefs.bufferFrames));
    audio->addRow("Buffer request",frames);
    auto format=new QLabel("48 kHz  •  Stereo");audio->addRow("Playback",format);
    auto hint=new QLabel("The audio driver may choose a different buffer size. Export settings are independent.");
    hint->setWordWrap(true);hint->setStyleSheet("color:#aab1bb;");audio->addRow(hint);
    auto audition=option(audio,"audition","Preview notes when editing",prefs.audition);
    auto editing=page(pages,"Editing");
    auto bpm=number(editing,"defaultBpm","New project tempo",60,200,prefs.initialBpm);
    bpm->setSuffix(" BPM");
    auto snap=new QComboBox;snap->setObjectName("snap");snap->addItems({"1/16","1/8","1/4","1/2"});
    snap->setCurrentIndex(prefs.snap);editing->addRow("Snap",snap);
    auto velocity=number(editing,"velocity","Note velocity",1,127,prefs.velocity);
    auto ghosts=option(editing,"ghosts","Show ghost notes",prefs.ghosts);
    auto hints=option(editing,"hints","Show workflow hints",prefs.hints);
    auto touch=option(editing,"touch","Touch layout • larger targets, one editor at a time",prefs.touch);
    auto buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel|QDialogButtonBox::RestoreDefaults);
    connect(buttons,&QDialogButtonBox::accepted,&d,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&d,&QDialog::reject);
    connect(buttons->button(QDialogButtonBox::RestoreDefaults),&QAbstractButton::clicked,&d,[&]{
        Preferences p;touch->setChecked(p.touch);device->setCurrentIndex(0);frames->setCurrentIndex(frames->findData(p.bufferFrames));
        audition->setChecked(p.audition);snap->setCurrentIndex(p.snap);velocity->setValue(p.velocity);
        bpm->setValue(p.initialBpm);hints->setChecked(p.hints);ghosts->setChecked(p.ghosts);
    });
    box->addWidget(buttons);d.resize(460,380);
    if(d.exec()!=QDialog::Accepted)return;
    Preferences next;
    next.outputId=device->currentData().toByteArray();next.bufferFrames=frames->currentData().toInt();
    next.audition=audition->isChecked();next.snap=snap->currentIndex();next.initialBpm=bpm->value();
    next.touch=touch->isChecked();
    next.velocity=velocity->value();next.ghosts=ghosts->isChecked();next.hints=hints->isChecked();
    if(!writePreferences(settingsPath,next)){
        error("Cannot safely save preferences. Check access or move the incompatible preferences file first.");return;
    }
    applyPreferences(next);
}
}
