// SPDX-License-Identifier: GPL-3.0-only
#include "selector.hpp"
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
    return (samples[samples.size()-8]+.05)/(samples[samples.size()/2]+.05);
}
int inspect(QComboBox* box,QString proof){
    using workflow::pump;
    CHECK(box && box->isVisible() && box->count()>=3);
    auto* list=box->view();
    const int first=box->currentIndex();
    const int next=first==0?1:box->count()-1;
    const int idle=first==0?2:0;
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
    sendMouse(list->viewport(),row.center(),QEvent::MouseMove,Qt::NoButton);
    pump();
    const double current=rowContrast(list,first),hover=rowContrast(list,next);
    const double plain=rowContrast(list,idle);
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
    for(auto theme:{Theme::Graphite,Theme::Midnight,Theme::Olive}){
        auto prefs=w.prefs;
        prefs.theme=theme;prefs.touch=theme==Theme::Olive;
        w.applyPreferences(prefs);pump();
        const auto base=dir+QString("/Theme-%1").arg(int(theme));
        int result=-1;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* box=dialog->findChild<QComboBox*>("format");
            if(!box || !box->isVisible())box=dialog->findChild<QComboBox*>("sampleRate");
            result=inspect(box,base);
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
