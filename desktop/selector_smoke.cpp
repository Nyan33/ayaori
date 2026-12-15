// SPDX-License-Identifier: GPL-3.0-only
#include "src/devices/ui/finish_art.hpp"
#include "selector.hpp"
#include "studio_finish.hpp"
#include "smoke_input.hpp"
#include "window.hpp"
#include <QAbstractItemView>
#include <QDialog>
#include <QDir>
#include <QTemporaryDir>
#include <QTabBar>
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
double relativeLight(QColor c){
    auto linear=[](double k){
        return k<=.04045?k/12.92:std::pow((k+.055)/1.055,2.4);
    };
    return .2126*linear(c.redF())+.7152*linear(c.greenF())+.0722*linear(c.blueF());
}
// Measure text pixels, not the current check mark or the focus border. A
// palette-only check would have missed the original stylesheet collision.
double rowContrast(QAbstractItemView* list,int index){
    const auto row=list->visualRect(list->model()->index(index,0)).intersected(list->viewport()->rect()).adjusted(34,6,-14,-6);
    if(row.isEmpty())return 0;
    const auto pixels=list->viewport()->grab(row).toImage();
    std::vector<double> samples;
    for(int y=0;y<pixels.height();++y)for(int x=0;x<pixels.width();++x)
        samples.push_back(relativeLight(pixels.pixelColor(x,y)));
    if(samples.size()<24)return 0;
    std::sort(samples.begin(),samples.end());
    const auto surface=samples[samples.size()/2];
    // Choose the expected ink polarity before measuring. Do not count
    // highlights around a pale key as proof of dark text on a light panel.
    return relativeLight(ink)<surface ? (surface+.05)/(samples[7]+.05)
                                      : (samples[samples.size()-8]+.05)/(surface+.05);
}
int inspect(QComboBox* box,QString proof){
    using workflow::pump;
    CHECK(box && box->isVisible() && box->count()>=2);
    auto* list=box->view();
    const int first=box->currentIndex();
    const int next=first==0?1:box->count()-1;
    int idle=0;
    while(idle<box->count() && (idle==first || idle==next))++idle;
    const auto selected=box->itemData(first);
    CHECK(box->grab().save(proof+"-closed.png"));
    tap(box,box->rect().center());pump();
    CHECK(list->isVisible());
    const auto row=list->visualRect(list->model()->index(next,0));
    CHECK(row.height()>=(box->minimumHeight()>=42?44:32));
    for(int i=0;i<box->count();++i)
        CHECK(list->visualRect(list->model()->index(i,0)).height()==row.height());
    CHECK(list->window()->grab().save(proof+"-popup.png"));
    CHECK(list->viewport()->rect().contains(row.center()));
    const double beforeHover=rowContrast(list,next);
    sendMouse(list->viewport(),row.center(),QEvent::MouseMove,Qt::NoButton);
    pump();
    const double current=rowContrast(list,first),hover=rowContrast(list,next);
    const double plain=idle<box->count()?rowContrast(list,idle):beforeHover;
    CHECK(list->window()->grab().save(proof+"-hover.png"));
    CHECK(box->currentIndex()==first && box->itemData(first)==selected);
    key(*list,Qt::Key_Home);pump();
    const double keyboard=rowContrast(list,0);
    CHECK(list->window()->grab().save(proof+"-keys.png"));
    std::printf("Selector %s current/hover/idle/keyboard: %.2f %.2f %.2f %.2f\n",
                box->objectName().toUtf8().constData(),current,hover,plain,keyboard);
    CHECK(std::min({current,hover,plain,keyboard})>=4.5);
    key(*list,Qt::Key_Escape);pump();
    CHECK(!list->isVisible() && box->currentIndex()==first);
    box->setFocus();
    key(*box,Qt::Key_Down,Qt::AltModifier);pump();
    CHECK(list->isVisible());
    key(*list,Qt::Key_End);key(*list,Qt::Key_Return);pump();
    CHECK(!list->isVisible() && box->currentIndex()==box->count()-1);
    return 0;
}
} // namespace
int selectorSmoke(const QString& dir){
    using workflow::pump;
    CHECK(QDir().mkpath(dir));
    for(auto* file:{"combo-up","combo-open","combo-down","popup","row-selected","row-hover","row-down",
                    "format-on","format-on-down","format-off","format-off-down"})
        CHECK(!QPixmap(":/ayaori/hardware/"+QString(file)+".png").isNull());
    QTemporaryDir tmp;CHECK(tmp.isValid());
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),tmp.path());
    auto& w=*owner;
    w.load(demo());w.resize(1440,900);w.show();w.activateWindow();pump();
    const auto& themes=firstRunThemes();
    CHECK(themes.size()==6);
    for(const auto& item:themes){
        CHECK(item.value!=Theme::Olive);
        auto p=w.prefs;
        p.theme=item.value;
        CHECK(writePreferences(tmp.filePath("legacy.json"),p));
        CHECK(readPreferences(tmp.filePath("legacy.json"))==p);
        auto ratio=[](QColor a,QColor b){
            auto x=relativeLight(a),y=relativeLight(b);
            return (std::max(x,y)+.05)/(std::min(x,y)+.05);
        };
        for(auto bg:{item.chassis,item.surface,studioFinish(item.value).bed}){
            CHECK(ratio(item.text,bg)>=4.5);
            CHECK(ratio(studioFinish(item.value).secondary,bg)>=4.5);
            for(int i=0;i<=int(Accent::Rose);++i)
                CHECK(ratio(themeAccent(item.value,Accent(i)),bg)>=4.5);
        }
    }
    for(auto theme:{Theme::Graphite,Theme::Midnight,Theme::Olive,Theme::Blackout,
                    Theme::SakuraMilk,Theme::SilverDesk,Theme::WarmIvory}){
        auto prefs=w.prefs;
        prefs.theme=theme;prefs.touch=theme==Theme::Olive || theme==Theme::SilverDesk;
        w.applyPreferences(prefs);pump();
        const auto base=dir+QString("/Theme-%1").arg(int(theme));
        CHECK(w.grab().save(base+"-studio.png"));
        if(theme!=Theme::Graphite && theme!=Theme::Olive){
            const auto& id=studioFinish(theme).theme.id;
            for(const auto& family:QList<QStringList>{{"key-up","key-latched","key-down"},
                    {"sync-off","sync-off-down","sync-on","sync-on-down"},
                    {"power-off","power-off-down","power-on","power-on-down"},{"fader"},{"dial"}}){
                QList<QImage> states;
                for(const auto& plate:family){
                    const auto name=plate+".png";
                    const auto rendered=devices::finishArt(name).toImage();
                    CHECK(!rendered.isNull() && rendered.hasAlphaChannel());
                    const QPixmap source(":/ayaori/finishes/"+id+"/"+name);
                    CHECK(rendered==source.toImage() && !states.contains(rendered));
                    states.append(rendered);
                }
            }
        }else CHECK(devices::finishArt("dial.png").isNull());
        if(theme==Theme::Blackout || studioFinish(theme).light){
            w.changeView(View::Mixer);pump();
            CHECK(w.mode==View::Mixer && w.grab().save(base+"-mixer.png"));
            if(studioFinish(theme).light){
                for(auto name:{"addMixerBus","resetPeaks","mute0","bus0","bus1","bus2"}){
                    auto* cap=w.findChild<QWidget*>(name);
                    CHECK(cap && cap->isVisible());
                    const auto face=cap->grab(cap->rect().adjusted(10,9,-10,-9)).toImage();
                    std::vector<double> light;
                    for(int y=0;y<face.height();++y)for(int x=0;x<face.width();++x)
                        light.push_back(relativeLight(face.pixelColor(x,y)));
                    CHECK(light.size()>=24);
                    std::sort(light.begin(),light.end());
                    const auto contrast=(light[light.size()/2]+.05)/(light[7]+.05);
                    std::printf("Mixer cap %s: %.2f\n",name,contrast);
                    CHECK(contrast>=4.5);
                }
            }
            w.changeView(View::Arrange);pump();
        }
        // Exercise the real Preferences selector and its Cancel transaction:
        // IDs include the retired Olive value, list indexes must not.
        bool preview=false;
        QTimer::singleShot(0,&w,[&]{
            auto* form=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!form)return;
            auto* choice=form->findChild<QComboBox*>("theme");
            if(choice && choice->isVisible() && choice->count()==(theme==Theme::Olive?7:6)
                    && choice->currentData().toInt()==int(theme)){
                const bool saved=form->grab().save(base+"-preferences.png");
                const auto other=studioFinish(theme).light ? Theme::Blackout : Theme::WarmIvory;
                choice->setCurrentIndex(choice->findData(int(other)));
                preview=saved && deck==studioFinish(other).theme.chassis
                    && ink==studioFinish(other).theme.text;
            }
            form->reject();
        });
        w.settings(SettingsPage::Theme);pump();
        CHECK(preview && w.prefs==prefs && deck==studioFinish(theme).theme.chassis);
        int result=-1;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* box=dialog->findChild<QComboBox*>("format");
            if(!box || !box->isVisible())box=dialog->findChild<QComboBox*>("sampleRate");
            result=inspect(box,base);
            auto* mode=dialog->findChild<QComboBox*>("exportType");
            if(result==0){
                // Exercise the exact formerly unreadable MIDI row. A new
                // export sheet without this switch cannot silently pass.
                const bool valid=mode && mode->isVisible() && mode->currentIndex()==0 &&
                    mode->count()==2 && mode->itemText(1)=="MIDI · Type 1";
                result=valid?inspect(mode,base+"-audio-midi"):-1;
            }
            dialog->reject();
        });
        w.exportFile();pump();CHECK(result==0);
        auto* tabs=w.findChild<QTabBar*>("browserPages");
        CHECK(tabs);
        tabs->setCurrentIndex(1);w.activateWindow();pump();
        auto* filter=w.findChild<QComboBox*>("catalogFilter");
        CHECK(filter);
        filter->setCurrentIndex(0);
        CHECK(inspect(filter,base+"-catalog")==0);
        tabs->setCurrentIndex(0);pump();
    }
    return 0;
}
} // namespace ui
