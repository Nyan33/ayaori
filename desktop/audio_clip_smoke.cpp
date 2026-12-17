// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "browser.hpp"
#include "../project_assets.hpp"
#include "audio_fades.hpp"
#include "smoke_input.hpp"
#include <QDialog>
#include <QFileDialog>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QElapsedTimer>
#include <QMimeData>
#include <QScrollArea>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QUrl>

namespace ui {
// The timeline suite drives the Studio export dialog in both layouts.
bool bounceAudioArrangement(Window&,const QString&);
namespace {
bool dropFile(Arrangement* a,QPoint point,const QList<QUrl>& files){
    QMimeData mime;mime.setUrls(files);
    QDragEnterEvent enter(point,Qt::CopyAction,&mime,Qt::LeftButton,{});
    QApplication::sendEvent(a,&enter);
    if(!enter.isAccepted())return false;
    QDropEvent drop(point,Qt::CopyAction,&mime,Qt::LeftButton,{});
    QApplication::sendEvent(a,&drop);
    return drop.isAccepted();
}
template<class Ready> bool waitFor(Ready ready){
    QElapsedTimer timeout;timeout.start();
    while(!ready() && timeout.elapsed()<5000)QApplication::processEvents(QEventLoop::AllEvents,20);
    return ready();
}
}
static int fadeWorkflow(Window& w,const QString& dir,const QString& library){
    const auto source=library+"/Afterglow.wav";
    {
        auto fixture=compile(demo(),44100);
        fixture.frames=44100*4;
        writeWav(fixture,pathOf(source));
    }
    const auto other=library+"/Mirage.wav";
    CHECK(QFile::copy(source,other));
    auto clean=Song::blank();clean.minimumTicks=0;w.load(std::move(clean));
    w.changeView(View::Arrange);w.prefs.touch=false;w.applyDensity();
    auto* a=w.arrange;
    w.activateWindow();a->setFocus(Qt::MouseFocusReason);workflow::pump();
    auto* fades=a->viewKey->menu()->findChild<QAction*>("showFades");
    auto* automatic=w.projectMenu->findChild<QAction*>("autoCrossfade");
    CHECK(fades && fades->isChecked() && automatic && !automatic->isChecked());
    auto* taller=a->viewKey->menu()->findChild<QAction*>("rowsTaller");
    auto* zoom=a->viewKey->menu()->findChild<QAction*>("timeIn");
    CHECK(zoom && taller);
    zoom->trigger();a->pan(0);
    for(int i=0;i<4;++i)taller->trigger();
    workflow::pump();
    auto at=[&](int beat){return QPoint(a->xAt(beat*PPQ),a->band(0).center().y());};
    auto& lane=w.song.tracks[0];
    CHECK(dropFile(a,at(1),{QUrl::fromLocalFile(source)}));
    CHECK(waitFor([&]{return lane.audioCount()==1;}));
    const auto first=lane.sample;
    const auto routing=std::make_unique<decltype(w.song.rack)>(w.song.rack);
    CHECK(dropFile(a,at(6),{QUrl::fromLocalFile(other)}));
    CHECK(waitFor([&]{return lane.audioCount()==2;}));
    CHECK(w.song.trackCount()==1 && lane.sample==first && *lane.audioAt(1).data==*first.data);
    CHECK(lane.audioAt(1).data!=first.data && !assets::sameSource(lane.audioAt(1).data,first.data));
    CHECK(assets::recordings(w.song).size()==2);
    CHECK(dropFile(a,at(12),{QUrl::fromLocalFile(source)}));
    CHECK(waitFor([&]{return lane.audioCount()==3;}));
    CHECK(lane.audioAt(2).data==first.data && assets::recordings(w.song).size()==2);
    w.undo();CHECK(lane.audioCount()==2);
    CHECK(lane.audioAt(1).region->tick==6*PPQ && lane.audioAt(1).region->label=="Mirage");
    CHECK(w.song.rack==*routing && !w.song.autoCrossfade);
    w.undo();CHECK(lane.audioCount()==1 && lane.sample==first);
    w.undo(true);CHECK(lane.audioCount()==2);
    // A group of audio clips moves in one edit. The note/automation tools
    // must not steal Ctrl-click from the bodies or Ctrl-drag from fades.
    const auto leftBody=at(3),rightBody=at(10);
    tap(a,leftBody);drag(a,rightBody,rightBody,Qt::ControlModifier);
    CHECK(a->clips.size()==2);
    drag(a,leftBody,at(4));
    CHECK(lane.sample.region->tick==2*PPQ && lane.audioAt(1).region->tick==7*PPQ);
    w.undo();CHECK(lane.sample==first && lane.audioAt(1).region->tick==6*PPQ);
    tap(a,at(15));CHECK(a->clips.empty());
    // Hit the corner, preview without committing, then cancel.
    const auto corner=a->fadeHandle(0,0,0,false);
    CHECK((corner-a->audioRect(0).topLeft()).manhattanLength()<=16);
    CHECK(a->audioHit(0,corner).kind==Arrangement::AudioHit::Length);
    const auto end=corner+QPoint(at(3).x()-at(1).x(),0);
    // Capture from the origin to preserve fractional DPI alignment. Compare
    // physical pixels before mouse-up, away from moving labels and handles.
    const auto strip=a->audioRect(0).united(a->audioRect(0,1));
    const auto scale=a->devicePixelRatioF();
    const QRect pixels(strip.topLeft()*scale,strip.size()*scale);
    auto frame=[&]{return a->grab({0,0,a->width(),strip.bottom()+1}).toImage().copy(pixels);};
    const int inset=qRound((end.x()-corner.x())*scale/4);
    const int rail=qRound((strip.top()+18)*scale)-pixels.top();
    const int upper=qRound(28*scale),lower=pixels.height()-qRound(9*scale);
    auto shaded=[&](const QImage& before,const QImage& preview,int x){
        const QRect title(x<pixels.width()/2?inset*3:pixels.width()-inset*3,0,8,rail);
        return preview.copy(title)==before.copy(title) &&
               qGray(preview.pixel(x,upper))+20<qGray(before.pixel(x,upper)) &&
               preview.pixel(x,lower)==before.pixel(x,lower);
    };
    const auto before=frame();
    CHECK(before.save(dir+"/fade-before.png"));
    sendMouse(a,corner,QEvent::MouseButtonPress);sendMouse(a,end,QEvent::MouseMove);
    CHECK(a->audioDrag && a->audioDrag->draft.fades[0].duration==FadeRate && lane.sample==first);
    const auto preview=frame();
    CHECK(preview.save(dir+"/fade-during.png"));
    CHECK(shaded(before,preview,inset));
    key(w,Qt::Key_Escape);sendMouse(a,end,QEvent::MouseButtonRelease);
    CHECK(!a->audioDrag && lane.sample==first);
    CHECK(frame()==before);
    drag(a,corner,end);
    CHECK(lane.sample.region->fades[0].duration==FadeRate);
    auto bend=a->fadeHandle(0,0,0,true);
    CHECK(a->audioHit(0,bend).kind==Arrangement::AudioHit::Bend);
    const auto bent=bend-QPoint(0,20);
    sendMouse(a,bend,QEvent::MouseButtonPress);sendMouse(a,bent,QEvent::MouseMove);
    const auto curved=frame();
    CHECK(curved.save(dir+"/fade-bend.png"));
    CHECK(shaded(before,curved,inset));
    const QPoint between(inset*5/2,pixels.height()/3);
    CHECK(qGray(curved.pixel(between))>qGray(preview.pixel(between))+20);
    sendMouse(a,bent,QEvent::MouseButtonRelease);
    CHECK(lane.sample.region->fades[0].tension==40);
    w.undo();CHECK(lane.sample.region->fades[0].tension==0 && lane.sample.region->fades[0].duration==FadeRate);
    w.undo(true);CHECK(lane.sample.region->fades[0].tension==40);
    auto handle=a->fadeHandle(0,1,1,false);
    const auto outEnd=handle-QPoint(at(3).x()-at(1).x(),0);
    sendMouse(a,handle,QEvent::MouseButtonPress);sendMouse(a,outEnd,QEvent::MouseMove);
    const int rightInset=pixels.width()-1-inset;
    CHECK(shaded(before,frame(),rightInset));
    sendMouse(a,outEnd,QEvent::MouseButtonRelease);
    CHECK(lane.audioAt(1).region->fades[1].duration==FadeRate);
    const auto after=frame();
    CHECK(after.save(dir+"/fade-after.png"));
    CHECK(shaded(before,after,rightInset));
    const auto fixed=std::make_unique<Song>(w.song);
    automatic->trigger();
    CHECK(automatic->isChecked() && w.song.autoCrossfade);
    auto envelope=[&]{return LaneFades(lane,w.clock,w.song.autoCrossfade);};
    CHECK(envelope().clips[1].edge[0].frames==Rate*3/2);
    w.undo();CHECK(!automatic->isChecked() && w.song==*fixed);
    w.undo(true);CHECK(w.song.autoCrossfade && automatic->isChecked());
    const auto cross=std::make_unique<Song>(w.song);
    const int middle=qRound((a->audioRect(0).right()+a->audioRect(0,1).left())*scale/2)-pixels.left();
    // Two crossing curves shade the same area just once.
    CHECK(frame().pixel(middle,upper)==after.pixel(rightInset,upper));
    key(*a,Qt::Key_F,Qt::ShiftModifier);
    CHECK(!fades->isChecked() && !a->showFades && w.song==*cross);
    CHECK(frame().pixel(middle,upper)==before.pixel(middle,upper));
    CHECK(a->audioHit(0,bend).kind==Arrangement::AudioHit::Body);
    fades->trigger();CHECK(a->showFades);
    auto curve=a->fadeHandle(0,1,0,true);
    CHECK(a->audioHit(0,curve).index==1);
    drag(a,curve,curve-QPoint(0,10));
    CHECK(lane.audioAt(1).region->fades[0].tension==-20 && lane.sample.region->fades[1].tension==20);
    w.undo();CHECK(w.song==*cross);
    drag(a,curve,curve-QPoint(0,10),Qt::ControlModifier);
    CHECK(lane.audioAt(1).region->fades[0].tension==20 && lane.sample.region->fades[1].tension==0);
    w.undo();CHECK(w.song==*cross);
    drag(a,curve,curve-QPoint(0,10),Qt::ShiftModifier);
    CHECK(lane.audioAt(1).region->fades[0].tension==20 && lane.sample.region->fades[1].tension==20);
    w.undo();CHECK(w.song==*cross);
    auto invoke=[&](QPoint point,QString parent,QString command){
        bool ok=false;QObject guard;
        QTimer::singleShot(0,&guard,[&]{
            auto* popup=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!popup)return;
            auto* owner=parent.isEmpty()?popup:popup->findChild<QMenu*>(parent);
            auto* action=owner?owner->findChild<QAction*>(command):nullptr;
            if(action && action->isEnabled()){action->trigger();ok=true;}
            popup->close();
        });
        tap(a,point,Qt::RightButton);workflow::pump();
        return ok;
    };
    CHECK(invoke(at(5),"fadeOutMenu","fadeSmooth"));
    CHECK(lane.sample.region->fades[1].smooth && lane.audioAt(1).region->fades[0].smooth);
    auto capture=[&](QString name){
        workflow::pump();
        auto strip=QRect(0,0,a->width(),a->band(0).bottom()+12);
        return a->grab(strip).save(dir+"/"+name+"-lane.png") && w.grab().save(dir+"/"+name+".png");
    };
    CHECK(capture("crossfade"));
    auto exit=a->fadeHandle(0,0,1,false);
    drag(a,exit,exit+QPoint(at(8).x()-at(6).x(),0));
    CHECK(lane.sample.region->fades[1].duration==FadeRate/2);
    auto right=a->audioRect(0,1).center();
    drag(a,right,right+QPoint(at(7).x()-at(6).x(),0));
    CHECK(lane.audioAt(1).region->tick==7*PPQ);
    CHECK(envelope().clips[1].edge[0].frames==Rate && envelope().clips[0].edge[1].frames==Rate/2);
    automatic->trigger();
    CHECK(!w.song.autoCrossfade && envelope().clips[1].edge[0].frames==0 && envelope().clips[0].edge[1].frames==Rate/2);
    w.undo();w.undo();
    CHECK(lane.audioAt(1).region->tick==6*PPQ && w.song.autoCrossfade);
    exit=a->fadeHandle(0,0,1,false);
    drag(a,exit,exit,Qt::AltModifier);
    CHECK(lane.sample.region->fades[1].duration==-1 && envelope().clips[0].edge[1].frames==Rate*3/2);
    CHECK(invoke(at(5),"fadeOutMenu","fadeCut"));
    CHECK(lane.sample.region->fades[1].duration==0);
    w.undo();CHECK(invoke(at(5),"fadeOutMenu","fadeLinear"));
    CHECK(!lane.sample.region->fades[1].smooth && !lane.audioAt(1).region->fades[0].smooth);
    // Double-click the later placement, not the original. The editor must
    // change only this placement, not the original PCM or first clip.
    sendMouse(a,at(10),QEvent::MouseButtonDblClick);workflow::pump();
    auto* panel=QApplication::activeModalWidget();
    CHECK(panel && panel->windowTitle().contains("Mirage"));
    auto* pitch=panel->findChild<QDoubleSpinBox*>("clipPitch");
    CHECK(pitch);pitch->setValue(2.5);
    panel->findChild<QPushButton*>("clipApply")->click();workflow::pump();
    CHECK(lane.audioAt(1).region->cents==250 && lane.sample.region->cents==0);
    CHECK(*lane.audioAt(1).data==*lane.sample.data && !assets::sameSource(lane.audioAt(1).data,lane.sample.data));
    // A two-second insert sits entirely inside the first recording.
    CHECK(dropFile(a,at(2),{QUrl::fromLocalFile(library+"/Moonrise.wav")}));
    CHECK(waitFor([&]{return lane.audioCount()==3;}));
    CHECK(envelope().clips[2].contained && envelope().clips[2].edge[0].frames==Rate/2);
    CHECK(capture("punch-in"));
    CHECK(invoke(at(4),{},"removeAudioClip"));CHECK(lane.audioCount()==2);
    w.undo();CHECK(lane.audioCount()==3 && envelope().clips[2].contained);
    CHECK(invoke(at(4),{},"duplicateAudioClip"));
    CHECK(lane.audioCount()==4 && lane.audioAt(3).data==lane.audioAt(2).data);
    w.undo();CHECK(lane.audioCount()==3);
    const auto nested=std::make_unique<Song>(w.song);
    const int frames=Rate*7;
    auto play=[&]{
        w.stop();w.sound.loop(false);w.sound.seek(0);
        std::vector<float> result(2*frames);
        if(!w.sound.start())return std::vector<float>{};
        for(int i=0;i<frames;i+=173)w.sound.pull(result.data()+2*i,std::min(173,frames-i));
        w.stop();return result;
    };
    const auto signal=play();CHECK(signal.size()==2*frames);
    automatic->trigger();CHECK(play()!=signal);
    w.undo();CHECK(play()==signal);
    const auto project=library+"/Layered.ayaori";
    CHECK(w.saveAs(project));
    w.newProject();CHECK(!w.song.autoCrossfade && !automatic->isChecked());
    CHECK(QFile::remove(source) && QFile::remove(other));
    w.openFile(project);workflow::pump();
    CHECK(w.song==*nested && automatic->isChecked() && play()==signal);
    CHECK(*lane.audioAt(1).data==*lane.sample.data && !assets::sameSource(lane.audioAt(1).data,lane.sample.data));
    const auto out=library+"/Layered.wav";
    CHECK(bounceAudioArrangement(w,out));
    auto wav=readWav(pathOf(out));
    CHECK(wav && wav->pcm.size()==signal.size());
    int peak=0;
    for(size_t n=0;n<signal.size();++n){
        CHECK(std::abs(quantize(signal[n])-wav->pcm[n])<=1);
        peak=std::max(peak,std::abs(int(wav->pcm[n])));
    }
    CHECK(peak>250);
    w.prefs.touch=true;w.applyDensity();workflow::pump();
    a->pan(0);
    auto touch=a->fadeHandle(0,0,0,false);
    const auto nestedIn=a->fadeHandle(0,2,0,false);
    CHECK(touch!=nestedIn && a->audioHit(0,nestedIn).index==2);
    CHECK(a->audioHit(0,touch).kind==Arrangement::AudioHit::Length && a->audioHit(0,touch).index==0);
    drag(a,touch,touch-QPoint(at(2).x()-at(1).x(),0));
    CHECK(lane.sample.region->fades[0].duration==FadeRate/2);
    CHECK(capture("touch-fade"));
    std::printf("Audio layer GUI: sibling edit, overlap, return, touch, Undo, save/load, %d live frames vs WAV, peak %d OK\n",frames,peak);
    return 0;
}
int audioClipSmoke(const QString& dir){
    QTemporaryDir root;
    CHECK(root.isValid() && !dir.isEmpty() && QDir().mkpath(dir));
    const auto library=root.filePath("Samples");
    CHECK(QDir().mkpath(library));
    const auto wav=library+"/Afterglow.wav";
    {
        auto fixture=compile(demo(),44100);
        fixture.frames=44100*4;
        writeWav(fixture,pathOf(wav));
    }
    auto session=std::make_unique<Window>(true,root.filePath("prefs.json"),library);
    auto& w=*session;
    w.resize(1240,760);w.show();w.activateWindow();workflow::pump();
    auto* a=w.arrange;
    const auto before=std::make_unique<Song>(w.song);
    const int tick=4*PPQ;
    const QPoint at{a->xAt(tick),a->band(0).center().y()};
    const auto url=QUrl::fromLocalFile(wav);
    auto* add=w.addMenu->findChild<QAction*>("addAudioClip");
    CHECK(add && w.song.trackCount()==0);
    auto chooseWav=[&](const QString& path){
        bool selected=false;QObject lifetime;
        QTimer::singleShot(0,&lifetime,[&]{
            if(auto* chooser=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){
                selected=true;
                if(path.isEmpty()){chooser->reject();return;}
                chooser->selectFile(path);static_cast<QDialog*>(chooser)->accept();
                if(chooser->isVisible())chooser->reject();
            }
        });
        add->trigger();
        return selected;
    };
    CHECK(chooseWav({}) && w.song==*before && !w.history.canUndo());
    w.seek(2*PPQ);
    CHECK(chooseWav(wav) && waitFor([&]{return w.song.trackCount()==1;}));
    const auto& menuSource=w.song.tracks[0].sample;
    CHECK(menuSource.region && menuSource.region->tick==2*PPQ && menuSource.region->fit==AudioFit::Original);
    auto* browser=w.browser;
    CHECK(waitFor([&]{return browser->filtered->mapFromSource(browser->fs->index(wav)).isValid();}));
    auto autoListen=browser->autoListen->isChecked();browser->autoListen->setChecked(true);
    browser->choose(browser->filtered->mapFromSource(browser->fs->index(wav)));
    // A newer manual preview owns the device even if the browser decode
    // completes afterwards with auto-listen on.
    CHECK(w.sound.previewClip(prepareAudio(menuSource,w.clock),false));
    const auto epoch=w.sound.previewGeneration();
    CHECK(waitFor([&]{return bool(browser->sample);}));
    CHECK(w.sound.previewGeneration()==epoch && w.sound.previewing() && !browser->previewing());
    browser->autoListen->setChecked(autoListen);w.sound.stopPreview();
    w.undo();CHECK(w.song==*before);
    // An in-flight decode may not resurrect its track in a new session.
    CHECK(dropFile(a,at,{url}));
    w.newProject();
    QThreadPool::globalInstance()->waitForDone(3000);workflow::pump();
    CHECK(w.song==*before && !w.history.canUndo());
    w.activateWindow();a->setFocus(Qt::MouseFocusReason);workflow::pump();
    CHECK(w.isActiveWindow());
    CHECK(!dropFile(a,at,{url,url}));
    CHECK(!dropFile(a,at,{QUrl("https://example.invalid/sound.wav")}));
    CHECK(!dropFile(a,{at.x(),2},{url}));
    CHECK(dropFile(a,at,{url}));
    CHECK(waitFor([&]{return w.song.trackCount()==1;}));
    const auto& slot=w.song.tracks[0].sample;
    CHECK(slot.region && slot.region->tick==tick && slot.region->mode==AudioMode::Stretch);
    CHECK(slot.region->fit==AudioFit::Original && slot.frames()==44100*4);
    CHECK(w.track==0 && w.trackTitle(0)=="Afterglow" && w.mode==View::Arrange);
    CHECK(a->audioRect(0).left()==a->xAt(tick));
    CHECK(!dropFile(a,{a->left()-10,at.y()},{url})); // external drops cannot overwrite a header
    w.undo();CHECK(w.song==*before);
    w.undo(true);CHECK(slot.region && slot.region->tick==tick);
    const auto first=a->audioRect(0).center();
    drag(a,first,first+QPoint(a->xAt(4*PPQ)-a->xAt(0),0));
    CHECK(slot.region->tick==tick+4*PPQ);
    w.undo();CHECK(slot.region->tick==tick);
    sendMouse(a,first,QEvent::MouseButtonPress);
    sendMouse(a,first+QPoint(89,0),QEvent::MouseMove);
    CHECK(a->audioDrag && a->audioDrag->moved);
    key(w,Qt::Key_Escape);
    sendMouse(a,first+QPoint(89,0),QEvent::MouseButtonRelease);
    CHECK(!a->audioDrag && slot.region->tick==tick);
    CHECK(w.grab().save(dir+"/arrangement.png"));
    auto open=[&]{
        sendMouse(a,a->audioRect(0).center(),QEvent::MouseButtonDblClick);workflow::pump();
        return qobject_cast<QDialog*>(QApplication::activeModalWidget());
    };
    auto* panel=open();
    CHECK(panel && panel->objectName()=="audioClipEditor");
    auto* wave=panel->findChild<QWidget*>("audioWaveform");
    auto* start=panel->findChild<QDoubleSpinBox*>("clipStart");
    auto* end=panel->findChild<QDoubleSpinBox*>("clipEnd");
    auto* mode=panel->findChild<QComboBox*>("clipMode");
    auto* fit=panel->findChild<QComboBox*>("clipFit");
    auto* pitch=panel->findChild<QDoubleSpinBox*>("clipPitch");
    auto* amount=panel->findChild<QDoubleSpinBox*>("clipAmount");
    CHECK(wave && start && end && mode && fit && pitch && amount);
    CHECK(mode->currentText()=="Stretch" && fit->currentText()=="Original");
    auto* formant=panel->findChild<QDoubleSpinBox*>("clipFormant");
    CHECK(formant && !formant->isVisible());
    mode->setCurrentText("Vocal");workflow::pump();
    CHECK(formant->isVisible() && formant->value()==0);
    formant->setValue(-4.4);mode->setCurrentText("Stretch");
    CHECK(!formant->isVisible());mode->setCurrentText("Vocal");
    CHECK(formant->value()==-4.4);
    mode->setCurrentText("Stretch");
    CHECK(!amount->isEnabled() && pitch->isEnabled());
    CHECK(panel->grab().save(dir+"/editor.png"));
    drag(wave,{9,30},{9+(wave->width()-18)/4,30});
    CHECK(std::abs(start->value()-1)<.01 && slot.first==0);
    drag(wave,{wave->width()-9,30},{9+3*(wave->width()-18)/4,30});
    CHECK(std::abs(end->value()-3)<.01);
    sendMouse(wave,{20,25},QEvent::MouseButtonDblClick);
    CHECK(start->value()==0 && end->value()==4);
    pitch->setValue(5.05);fit->setCurrentIndex(2);amount->setValue(4);
    mode->setCurrentIndex(1);CHECK(!pitch->isEnabled() && std::abs(pitch->value()-12.)<.01);
    mode->setCurrentIndex(0);CHECK(pitch->isEnabled() && pitch->value()==5.05);
    key(*panel,Qt::Key_Escape);workflow::pump();
    CHECK(slot.region->cents==0 && slot.region->fit==AudioFit::Original && !QApplication::activeModalWidget());
    panel=open();CHECK(panel);
    panel->findChild<QDoubleSpinBox*>("clipStart")->setValue(.5);
    panel->findChild<QDoubleSpinBox*>("clipEnd")->setValue(3.75);
    panel->findChild<QComboBox*>("clipFit")->setCurrentIndex(3);
    panel->findChild<QDoubleSpinBox*>("clipAmount")->setValue(1.25);
    panel->findChild<QDoubleSpinBox*>("clipPitch")->setValue(5.05);
    panel->findChild<QSpinBox*>("clipLoops")->setValue(3);
    const auto atRest=w.sound.position();
    const auto& originalSource=w.song.tracks[0].sample;
    const auto savedSource=originalSource;
    auto* play=panel->findChild<QToolButton*>("clipPlay");
    auto* stop=panel->findChild<QToolButton*>("clipStop");
    auto* loop=panel->findChild<QToolButton*>("clipRepeat");
    CHECK(play && stop && loop && !loop->isChecked());
    loop->click();play->click();CHECK(waitFor([&]{return w.sound.previewing();}));
    CHECK(!w.browser->previewing());
    auto preview=w.song.tracks[0].sample;
    preview.first=22050;preview.last=165375;
    auto& r=*preview.region;
    r.repeats=3;r.fit=AudioFit::Seconds;r.amount=1250;r.cents=505;
    const auto plan=prepareAudio(preview,timelineRange(w.song,Rate,MaxSongTicks));
    const auto duration=audioRange(*plan);
    std::vector<float> rendered(360000),audition(360000);
    readAudio(*plan,duration.first,180000,rendered.data());
    for(int pass=0;pass<2;++pass){
        for(int i=0;i<180000;i+=279){
            w.sound.pull(audition.data()+2*i,std::min(279,180000-i));
            if(!pass && i==279*164){
                QMetaObject::invokeMethod(&w.pulse,"timeout",Qt::DirectConnection);
                CHECK(panel->grab().save(dir+"/playing.png"));
            }
        }
        CHECK(audition==rendered && w.sound.previewing() && w.sound.position()==atRest);
    }
    stop->click();CHECK(!w.sound.previewing());
    w.sound.pull(audition.data(),256);
    CHECK(std::all_of(audition.begin(),audition.begin()+512,[](float x){return x==0;}));
    loop->click();
    play->click();CHECK(waitFor([&]{return w.sound.previewing();}));
    w.sound.pull(audition.data(),180000);
    CHECK(!w.sound.previewing() && w.sound.position()==atRest && audition==rendered);
    CHECK(originalSource==savedSource);
    play->click();stop->click();
    QThreadPool::globalInstance()->waitForDone(3000);workflow::pump();
    CHECK(!w.sound.previewing());
    CHECK(panel->grab().save(dir+"/adjusted.png"));
    panel->findChild<QPushButton*>("clipApply")->click();workflow::pump();
    CHECK(slot.first==22050 && slot.last==165375 && slot.region->amount==1250 && slot.region->cents==505);
    CHECK(slot.region->repeats==3 && slot.region->fit==AudioFit::Seconds);
    auto range=audioSpan(slot,w.clock);
    CHECK(range.end-range.first==180000);
    w.undo();CHECK(slot.first==0 && slot.end()==176400 && slot.region->amount==0 && !slot.region->cents);
    w.undo(true);CHECK(slot.region->amount==1250);
    CHECK(w.grab().save(dir+"/loops.png"));
    // A worker prepares the vocal envelope. Cancellation must not commit
    // delayed results; applying must agree exactly with the dry preview.
    const auto unprocessed=slot;
    panel=open();CHECK(panel);
    panel->findChild<QComboBox*>("clipMode")->setCurrentText("Vocal");
    panel->findChild<QDoubleSpinBox*>("clipFormant")->setValue(-4.4);
    panel->findChild<QPushButton*>("clipApply")->click();
    panel->reject();
    QThreadPool::globalInstance()->waitForDone(3000);workflow::pump();
    CHECK(slot==unprocessed && !QApplication::activeModalWidget());
    panel=open();CHECK(panel);
    panel->findChild<QComboBox*>("clipMode")->setCurrentText("Vocal");
    panel->findChild<QDoubleSpinBox*>("clipFormant")->setValue(-4.4);
    panel->findChild<QToolButton*>("clipPlay")->click();
    CHECK(waitFor([&]{return w.sound.previewing();}));
    w.sound.pull(audition.data(),180000);
    CHECK(!w.sound.previewing() && audition!=rendered);
    CHECK(panel->grab().save(dir+"/vocal.png"));
    panel->findChild<QPushButton*>("clipApply")->click();
    CHECK(waitFor([&]{return !QApplication::activeModalWidget();}));
    CHECK(slot.region->mode==AudioMode::Vocal && slot.region->formant==-440);
    auto treated=prepareAudio(slot,w.clock);
    readAudio(*treated,audioRange(*treated).first,180000,rendered.data());
    CHECK(audition==rendered && w.sound.position()==atRest);
    w.undo();CHECK(slot==unprocessed);
    const auto replacement=library+"/Moonrise.wav";
    {
        auto fixture=compile(demo(),Rate);fixture.frames=Rate*2;
        writeWav(fixture,pathOf(replacement));
    }
    const auto invalid=library+"/Broken.wav";
    {QFile f(invalid);CHECK(f.open(QIODevice::WriteOnly) && f.write("not a WAV")==9);}
    const auto original=slot;
    panel=open();CHECK(panel);
    auto choose=[&](QString path){
        bool selected=false;
        QTimer::singleShot(0,panel,[&]{
            if(auto* chooser=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){
                selected=true;chooser->selectFile(path);static_cast<QDialog*>(chooser)->accept();
                if(chooser->isVisible())chooser->reject();
            }
        });
        auto* button=panel->findChild<QPushButton*>("clipReplace");
        button->click();
        return selected && waitFor([&]{return button->isEnabled();});
    };
    CHECK(choose(invalid));
    CHECK(slot==original && panel->findChild<QDoubleSpinBox*>("clipStart")->value()==.5);
    CHECK(choose(replacement));
    CHECK(slot==original && panel->findChild<QDoubleSpinBox*>("clipEnd")->value()==2);
    panel->findChild<QPushButton*>("clipApply")->click();workflow::pump();
    CHECK(slot.data!=original.data && slot.data->rate==Rate && slot.region==original.region && !slot.first && !slot.last);
    CHECK(w.song.retainedAudio.size()==1 && w.song.retainedAudio.front().data==original.data);
    // Replace by a byte-identical file in another folder, including the
    // same basename. The identity change alone needs an undo transaction.
    const auto alias=library+"/Alias/Moonrise.wav";
    CHECK(QDir().mkpath(library+"/Alias") && QFile::copy(replacement,alias));
    const auto active=slot;
    panel=open();CHECK(panel && choose(alias));
    panel->findChild<QPushButton*>("clipApply")->click();workflow::pump();
    CHECK(slot!=active && *slot.data==*active.data && slot.data->source.identity!=active.data->source.identity);
    CHECK(w.song.retainedAudio.size()==2 && w.song.retainedAudio.back().data==active.data);
    w.undo();CHECK(slot==active && w.song.retainedAudio.size()==1);
    w.undo(true);CHECK(slot!=active && w.song.retainedAudio.size()==2);
    w.undo();w.undo();CHECK(slot==original && w.song.retainedAudio.empty());
    w.changeView(View::Mixer);workflow::pump();
    w.mixer->openSource(0);workflow::pump();
    CHECK(QApplication::activeModalWidget() && QApplication::activeModalWidget()->objectName()=="audioClipEditor");
    QApplication::activeModalWidget()->close();workflow::pump();
    CHECK(w.mode==View::Mixer && slot==original);
    w.changeView(View::Arrange);workflow::pump();
    auto makeSampler=[&](bool whole){
        auto* dialog=open();
        if(!dialog)return false;
        auto* create=dialog->findChild<QPushButton*>(whole?"clipSampleAll":"clipSampleCut");
        if(!create || !create->isEnabled())return false;
        if(whole){create->setFocus(Qt::TabFocusReason);key(*create,Qt::Key_Space);}
        else tap(create,create->rect().center());
        workflow::pump();
        return w.mode==View::Piano && w.roll->isVisible() && !QApplication::activeModalWidget();
    };
    CHECK(makeSampler(false));
    CHECK(w.track==1 && w.song.tracks[1].sample.data==slot.data && w.song.tracks[1].sample==slot.sampler());
    CHECK(w.clip().notes.empty() && w.song.trackCount()==2);
    w.undo();CHECK(w.song.trackCount()==1 && w.mode==View::Arrange);
    w.undo(true);CHECK(w.song.trackCount()==2);
    w.select(1,0);w.changeView(View::Piano);workflow::pump();
    CHECK(w.slide->isVisible() && w.slide->isEnabled());
    tap(w.roll,w.roll->noteRect({0,0,Step,60,96}).center());
    CHECK(w.clip().notes.size()==1 && w.clip().notes.front().pitch==60);
    {
        auto playback=compile(w.song);
        std::vector<float> output(Rate/2);
        renderTrack(playback,1,0,Rate/4,output.data());
        CHECK(std::any_of(output.begin(),output.end(),[](float v){return std::abs(v)>.001;}));
        tap(w.slide,w.slide->rect().center());
        tap(w.roll,w.roll->noteRect({0,Step,Step,65,96}).center());
        CHECK(w.clip().notes.size()==2 && w.clip().notes.back().slideNote);
        auto bent=compile(w.song);
        CHECK(bent.tones.size()==1 && bent.tones.front().glide);
        std::vector<float> altered(output.size());
        renderTrack(bent,1,0,Rate/4,altered.data());
        CHECK(output!=altered);
        w.undo();tap(w.slide,w.slide->rect().center());
        CHECK(w.clip().notes.size()==1 && w.roll->tool==Roll::Draw);
    }
    w.changeView(View::Arrange);workflow::pump();
    CHECK(makeSampler(true));
    CHECK(w.track==2 && w.song.tracks[2].sample==slot.sampler(true));
    CHECK(w.song.tracks[2].sample.data==slot.data);
    CHECK(w.song.tracks[1].sample.first==22050 && w.song.tracks[2].sample.first==0);
    w.changeView(View::Arrange);workflow::pump();
    const auto project=root.filePath("Session.ayaori");
    CHECK(w.saveAs(project));
    const auto expected=std::make_unique<Song>(w.song);
    w.newProject();CHECK(w.song.trackCount()==0);
    CHECK(QFile::remove(wav)); // embedded PCM, not a local link
    w.openFile(project);CHECK(w.song==*expected);
    CHECK(slot.data==w.song.tracks[1].sample.data && slot.data==w.song.tracks[2].sample.data);
    CHECK(a->audioRect(0).left()==a->xAt(tick));
    // Same controls and independently reachable trim/sampler targets from
    // desktop through a compact touch window; no horizontal content scroll.
    for(bool touch:{false,true}){
        w.prefs.touch=touch;w.applyDensity();workflow::pump();
        panel=open();CHECK(panel);
        for(auto size:{QSize(346,276),QSize(412,680),QSize(560,400),QSize(655,510),QSize(788,478)}){
            panel->resize(size);workflow::pump();
            auto* area=panel->findChild<QScrollArea*>();
            CHECK(area && !area->horizontalScrollBar()->maximum());
            for(auto id:{"clipPlay","clipStop","clipRepeat","clipReplace","clipStart","clipEnd",
                         "clipPitch","clipMode","clipFit","clipAmount","clipLoops","clipSampleAll",
                         "clipSampleCut","clipCancel","clipApply"}){
                auto* field=panel->findChild<QWidget*>(id);
                CHECK(field && field->isVisible() && field->height()>=(touch?44:32));
                const auto centre=field->rect().center();
                const auto point=field->mapTo(panel,centre);
                CHECK(point.x()>=0 && point.x()<panel->width());
                if(area->isAncestorOf(field)){
                    CHECK(field->isEnabled());
                    field->setFocus(Qt::TabFocusReason);workflow::pump();
                    CHECK(field->hasFocus());
                    const QRect actual(field->mapTo(area->viewport(),QPoint()),field->size());
                    CHECK(area->viewport()->rect().contains(actual));
                }
            }
            auto* selector=panel->findChild<QComboBox*>("clipMode");
            selector->setCurrentText("Vocal");workflow::pump();
            formant=panel->findChild<QDoubleSpinBox*>("clipFormant");
            formant->setFocus(Qt::TabFocusReason);workflow::pump();
            CHECK(formant->isVisible() && area->viewport()->rect().contains(
                QRect(formant->mapTo(area->viewport(),QPoint()),formant->size())));
            CHECK(!area->horizontalScrollBar()->maximum());
            if(touch && size.width()==412)CHECK(panel->grab().save(dir+"/touch-vocal.png"));
            selector->setCurrentText("Stretch");workflow::pump();
            area->verticalScrollBar()->setValue(0);workflow::pump();
            if(touch && size.width()==412)CHECK(panel->grab().save(dir+"/touch.png"));
            if(touch && size.width()==346)CHECK(panel->grab().save(dir+"/compact.png"));
            if(!touch && size.width()==788)CHECK(panel->grab().save(dir+"/desktop.png"));
        }
        panel->reject();workflow::pump();
    }
    return fadeWorkflow(w,dir,library);
}
}
