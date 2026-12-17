// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "load_meter.hpp"
#include "browser.hpp"
#include "smoke_input.hpp"
#include "export.hpp"
#include <QDir>
#include <QScrollArea>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <vector>

namespace ui {
namespace {
int railGeometry(Window& w){
    QWidget* rail=w.transport->parentWidget();
    CHECK(rail->height()==(w.prefs.touch?56:50));
    CHECK(w.menus->isVisible()!=w.touchMenu->isVisible());
    CHECK(w.metronome->isVisible() && w.followPlayhead->isVisible());
    CHECK(w.time->width()>=w.time->minimumWidth());
    CHECK(w.time->width()>=w.time->fontMetrics().horizontalAdvance("32769.32.16")+2);
    const auto bpm=w.tempo->fontMetrics().horizontalAdvance("200 BPM");
    if(w.tempo->width()<bpm+8)
        std::fprintf(stderr,"Tempo: width=%d, glyphs=%d, font=%d, timer=%d, touch=%d, rail=%d\n",
            w.tempo->width(),bpm,w.tempo->font().pixelSize(),w.time->minimumWidth(),int(w.prefs.touch),rail->width());
    CHECK(w.tempo->width()>=bpm+8);
    CHECK(w.metronome->parentWidget()==w.play->parentWidget());
    CHECK(w.followPlayhead->parentWidget()==w.play->parentWidget());
    std::vector<QRect> occupied;
    for(QWidget* control:rail->findChildren<QWidget*>()){
        if(!control->isVisible())continue;
        auto* button=dynamic_cast<Button*>(control);
        if(!button && control!=w.tempo && control!=w.menus && control!=w.audioMeter &&
           control!=w.time->parentWidget())continue;
        const QRect rect(control->mapTo(rail,QPoint()),control->size());
        auto* hit=rail->childAt(rect.center());
        if(!rail->rect().contains(rect) || !control->parentWidget()->rect().contains(control->geometry()) ||
           !hit || (hit!=control && !control->isAncestorOf(hit))){
            std::fprintf(stderr,"%s: %d,%d %dx%d in %dx%d; hit %s\n",qPrintable(control->objectName()),
                rect.x(),rect.y(),rect.width(),rect.height(),rail->width(),rail->height(),
                hit?qPrintable(hit->objectName()):"none");
            return 1;
        }
        for(const auto& other:occupied)if(rect.intersects(other)){
            std::fprintf(stderr,"%s: %d..%d overlaps %d..%d on %dpx rail (touch=%d)\n",
                qPrintable(control->objectName()),rect.left(),rect.right(),other.left(),other.right(),
                rail->width(),int(w.prefs.touch));
            return 1;
        }
        if(button && w.prefs.touch)CHECK(rect.width()>=44 && rect.height()>=44);
        occupied.push_back(rect);
    }
    CHECK(occupied.size()==15); // menu, six transport keys, BPM, position, DSP, five editor keys
    return 0;
}
}

int transportSmoke(const QString& dir){
    using namespace workflow;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    QScrollArea viewport;
    auto owner=std::make_unique<Window>(true,tmp.filePath("studio.json"),tmp.path());
    auto& w=*owner;
    const auto desktop=QSize(1440,820);
    w.resize(desktop);w.show();w.activateWindow();pump();
    if(w.size()!=desktop || qEnvironmentVariableIsSet("AYAORI_SMOKE_VIEWPORT")){
        viewport.resize(960,660);viewport.setWidgetResizable(false);viewport.setWidget(&w);
        w.resize(desktop);w.show();viewport.show();viewport.activateWindow();pump();
    }
    w.pulse.stop(); // Drive UI and audio independently, no audio endpoint required.
    auto click=[&](Button* key){
        if(viewport.widget())viewport.ensureWidgetVisible(key);
        tap(key,key->rect().center());pump();
    };
    CHECK(!w.metronome->isChecked() && !w.followPlayhead->isChecked());
    CHECK(!w.sound.metronome() && !w.history.canUndo());
    auto empty=std::make_unique<Song>(w.song);
    std::array<float,1024> block{};
    auto silent=[&]{return std::all_of(block.begin(),block.end(),[](float v){return v==0;});};
    click(w.play);CHECK(w.sound.playing());w.sound.pull(block.data(),512);CHECK(silent());
    w.stop();click(w.metronome);CHECK(w.sound.metronome() && !w.sound.playing());
    click(w.play);CHECK(w.sound.playing());w.sound.pull(block.data(),512);CHECK(!silent());
    CHECK(w.sound.getPeak()>0 && !w.sound.monitor.peak[2*devices::Master].load());w.refresh();
    // Exercise the file writer while the monitor click is running.
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=PPQ;
    auto path=pathOf(tmp.filePath("No-click.wav"));
    exportSong(w.song,path,spec);auto audio=readWav(path);
    CHECK(audio && !audio->pcm.empty() && std::all_of(audio->pcm.begin(),audio->pcm.end(),[](auto n){return n==0;}));
    w.stop();CHECK(w.song==*empty && !w.history.canUndo());
    click(w.metronome);CHECK(!w.sound.metronome());

    auto song=std::make_unique<Song>(Song::blank(120));CHECK(song->activate(0));
    auto& row=song->tracks[0];row.name="Guide";row.generator=2;
    row.placements[0]={8*ClipTicks,8*ClipTicks};
    for(int beat=0;beat<8*ClipTicks/PPQ;++beat)
        row.clips[0].notes.push_back({song->nextId++,beat*PPQ,PPQ/2,60+beat%5,90});
    const auto file=tmp.filePath("Guide.ayaori");
    saveSong(*song,pathOf(file));w.openFile(file);pump();w.select(0,0);
    CHECK(w.song==*song && !w.history.canUndo());
    if(w.sound.looping())click(w.loop);
    for(const bool touch:{false,true,false}){
        auto prefs=w.prefs;prefs.touch=touch;w.applyPreferences(prefs);
        CHECK(!railGeometry(w));
        for(const int width:{820,899,900,920,1024,1200,1440,820}){
            w.resize(width,width==820?512:720);CHECK(w.width()==width && w.transport->parentWidget()->width()==width);
            for(int i=0;i<2;++i){
                w.toggleBrowser();CHECK(!railGeometry(w));
                for(int pass=0;pass<5;++pass)pump();
                CHECK(!railGeometry(w));
            }
        }
        if(touch){
            click(w.metronome);click(w.followPlayhead);
            CHECK(w.metronome->isChecked() && w.followPlayhead->isChecked());
            CHECK(w.transport->parentWidget()->grab().save(dir+"/Header-820.png"));
            click(w.followPlayhead);click(w.metronome);
        }
    }

    w.resize(desktop);pump();CHECK(!railGeometry(w));
    // Both editors must remain stationary with follow disabled, including
    // when the cursor crosses the last visible tick. Re-enable in motion:
    // no seek, no selection changes, no jumping a grid cell at a time.
    for(const bool piano:{false,true}){
        w.stop();w.seek(0);
        if(piano){w.setFocus();key(w,Qt::Key_F7);CHECK(w.mode==View::Piano);}
        auto* pane=piano?static_cast<TimelinePane*>(w.roll):static_cast<TimelinePane*>(w.arrange);
        auto* bar=piano?w.roll->horizontal:w.arrange->horizontal;
        auto& page=pane->page;
        pane->pan(0);w.seek(page.end()-2);
        w.roll->selected=w.clip().notes.front().id;
        const int chosen=w.arrange->selectedId;
        const int base=w.roll->bases[0];
        click(w.play);CHECK(w.sound.playing());
        w.sound.pull(block.data(),512);w.refresh();CHECK(w.tick()>=page.end() && page.first==0);
        const int at=w.tick(),frame=w.sound.position();
        click(w.followPlayhead);
        CHECK(w.followPlayhead->isChecked() && w.sound.position()==frame);
        CHECK(page.first==at-page.length*2/5);
        for(int i=0;i<20;++i){
            const int anchor=page.first;
            w.sound.pull(block.data(),256);w.refresh();
            CHECK(page.first==w.tick()-page.length*2/5 && page.first>anchor && page.first-anchor<Step);
        }
        bar->setSliderDown(true);const int hold=page.first;
        w.sound.pull(block.data(),512);w.refresh();CHECK(page.first==hold);
        bar->setSliderDown(false);w.refresh();CHECK(page.first>hold);
        click(w.metronome);CHECK(w.sound.metronome());
        CHECK(w.grab().save(dir+(piano?"/Follow-piano.png":"/Follow-arrange.png")));
        click(w.metronome);
        w.sound.seek(w.clock.frame(PPQ));w.refresh();CHECK(page.first==0);
        w.sound.seek(frame);w.refresh();CHECK(page.first==at-page.length*2/5);
        click(w.followPlayhead);CHECK(!w.followPlayhead->isChecked());
        w.sound.seek(w.clock.frame(2*PPQ));w.refresh();CHECK(page.first==at-page.length*2/5);
        w.stop();click(w.followPlayhead);CHECK(page.first==at-page.length*2/5);
        click(w.followPlayhead);
        CHECK(w.track==0 && w.slot==0 && w.roll->selected==w.clip().notes.front().id);
        CHECK(w.arrange->selectedId==chosen && w.roll->bases[0]==base);
        CHECK(w.song==*song && !w.history.canUndo());
    }
    std::puts("Transport: independent monitor-only click and precise opt-in follow; touch, scroll, loop and WAV isolation.");
    return 0;
}
}
