// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "ay_runtime.hpp"
#include "legacy_fixture.hpp"
#include "smoke_input.hpp"
#include "export.hpp"
#include <QAbstractItemView>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtEndian>
#include <cmath>

namespace ui {
namespace {
constexpr int measure=4*PPQ;
constexpr int start(int b){return (b-1)*measure;}
void refocus(Window& w){
    w.activateWindow();w.setFocus();workflow::pump();
}
bool inputBar(Window& w,int number,auto command){
    refocus(w);bool ok=false;
    QTimer::singleShot(0,&w,[&]{
        auto* d=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        d->setIntValue(number);ok=d->intValue()==number;d->accept();
    });
    command();refocus(w);
    return ok;
}
bool navigate(Window& w,int b){
    return inputBar(w,b,[&]{key(w,Qt::Key_G,Qt::ControlModifier);})
        && w.tick()==start(b) && w.arrange->isVisible();
}
bool adjust(Window& w,QPoint hit,const QString& id,int n){
    bool ok=false;
    QTimer::singleShot(0,&w,[&]{
        auto* m=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!m)return;
        for(auto* item:m->actions())if(item->objectName()==id){
            m->close();
            ok=inputBar(w,n,[&]{item->trigger();});
            return;
        }
        m->close();
    });
    tap(w.arrange,hit,Qt::RightButton);refocus(w);return ok;
}
void wheel(Window& w,int at,int y,Qt::KeyboardModifier mod){
    auto* a=w.arrange;
    QPoint p(a->xAt(at),a->head()-2);
    QWheelEvent event(p,a->mapToGlobal(p),{},QPoint(0,y),Qt::NoButton,mod,Qt::NoScrollPhase,false);
    QApplication::sendEvent(a,&event);
}
bool bounce(Window& w,const QString& path,bool midi,int range,int first=1,int last=1,QString proof={}){
    bool ok=false;
    QTimer watch;watch.setSingleShot(true);
    QObject::connect(&watch,&QTimer::timeout,&w,[&]{
        if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();
    });
    watch.start(75000);
    QTimer::singleShot(0,&w,[&]{
        auto* dialog=QApplication::activeModalWidget();
        if(!dialog || dialog->objectName()!="exportDialog")return;
        auto* format=dialog->findChild<QComboBox*>("format");
        auto* area=dialog->findChild<QComboBox*>("range");
        auto* from=dialog->findChild<QSpinBox*>("firstBar");
        auto* to=dialog->findChild<QSpinBox*>("lastBar");
        auto* line=dialog->findChild<QLineEdit*>("destination");
        auto* button=dialog->findChild<QPushButton*>("render");
        if(!format || !area || !from || !to || !line || !button || area->findData(range)<0){
            dialog->close();return;
        }
        if(midi)dialog->findChild<QComboBox*>("exportType")->setCurrentIndex(1);
        else format->setCurrentIndex(0);
        area->setCurrentIndex(area->findData(range));
        if(range==2){
            from->setValue(first);to->setValue(last);
            if(from->value()!=first || to->value()!=last){dialog->close();return;}
        }
        line->setText(path);workflow::pump();
        if(!proof.isEmpty()&&!dialog->grab().save(proof)){dialog->close();return;}
        ok=true;button->click();
    });
    w.exportFile();watch.stop();refocus(w);
    return ok && QFileInfo(path).size()>16;
}
int compareLoop(const Song& song,const QString& file,int rate){
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.rate=rate;
    spec.first=song.cycle.first;spec.end=song.cycle.end;
    if(rate!=Rate)exportSong(song,pathOf(file),spec);
    auto wav=readWav(pathOf(file));
    const int frames=4*rate,startFrame=rate*2*128;
    CHECK(wav && wav->rate==rate && wav->frames()==frames && wav->channels==2);
    auto live=std::make_unique<Sound>(true);
    live->publish(compile(song,rate));live->loop(true);live->seek(startFrame);CHECK(live->start());
    std::array<float,1024> played{};
    int peak=0,wraps=0;
    for(int pos=0;pos<2*frames+512;pos+=512){
        live->pull(played.data(),512);
        for(int i=0;i<512;++i){
            if(pos+i && (pos+i)%frames==0)++wraps;
            for(int c=0;c<2;++c){
                const int reference=wav->pcm[2*((pos+i)%frames)+c];
                const int actual=quantize(played[i*2+c]);
                CHECK(std::abs(actual-reference)<=1);
                peak=std::max(peak,std::abs(reference));
            }
        }
        CHECK(live->position()==startFrame+(pos+512)%frames);
    }
    CHECK(peak>256 && wraps==2);
    std::printf("Bar 129 @ %d Hz: %d frames, two exact wraps (%d + %d), peak=%d\n",
        rate,frames,frames%512,(512-frames%512)%512,peak);
    return 0;
}
int selectionBoundary(Window& w){
    // One whole motif fits exactly; one extra source note must block the
    // entire duplicate, without using IDs or extending the source.
    for(const int count:{MaxNotes/2,MaxNotes/2+1}){
        auto fixture=Song::blank();
        CHECK(fixture.activate(2));
        auto& channel=fixture.tracks[2];
        channel.placements[0]={count*Step,count*Step,-1};
        for(int i=0;i<count;++i)
            channel.clips[0].notes.push_back({fixture.nextId++,i*Step,Step,61+i%5,87});
        CHECK(fixture.valid());
        w.load(std::move(fixture));refocus(w);
        key(w,Qt::Key_F7);
        const auto before=std::make_unique<Song>(w.song);
        key(*w.roll,Qt::Key_A,Qt::ControlModifier);
        CHECK(int(w.roll->chosenNotes().size())==count);
        key(*w.roll,Qt::Key_D,Qt::ControlModifier);
        if(count==MaxNotes/2){
            CHECK(w.clip().notes.size()==MaxNotes && int(w.roll->chosenNotes().size())==count);
            CHECK(w.clip().notes.back().tick==(MaxNotes-1)*Step);
            key(*w.roll,Qt::Key_Z,Qt::ControlModifier);
        }else CHECK(w.status->isVisible());
        CHECK(*before==w.song && !w.history.canUndo());
    }
    w.newProject();refocus(w);return 0;
}
int checkNoteRender(Window& w,int count,int spacing){
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto path=tmp.filePath("selection.ayaori");
    CHECK(w.saveAs(path));
    const auto restored=std::make_unique<Song>(readSong(pathOf(path)));
    CHECK(*restored==w.song);
    const auto output=pathOf(tmp.filePath("selection.wav"));
    ExportSpec spec;spec.encoding=Encoding::Pcm16;spec.end=count*spacing;
    exportSong(*restored,output,spec);
    const auto wav=readWav(output);
    CHECK(wav && wav->rate==Rate && wav->channels==2 && wav->frames()==w.clock.frame(spec.end));
    const auto live=std::make_unique<Sound>(true);
    live->publish(compile(*restored));live->loop(false);CHECK(live->start());
    std::array<float,2*113> block{};
    std::vector<int> peaks(count);
    for(int pos=0,hit=0;pos<wav->frames();pos+=113){
        const int n=std::min(113,int(wav->frames())-pos);
        live->pull(block.data(),n);
        for(int i=0;i<n;++i){
            if(pos+i>=w.clock.frame((hit+1)*spacing))++hit;
            for(int c=0;c<2;++c){
                const int sample=wav->pcm[(pos+i)*2+c];
                CHECK(std::abs(sample-quantize(block[i*2+c]))<=1);
                peaks[hit]=std::max(peaks[hit],std::abs(sample));
            }
        }
    }
    const int minimum=*std::min_element(peaks.begin(),peaks.end());
    CHECK(minimum>128);
    std::printf("Note selection: %d spans, minimum peak %d, project reopen + 48 kHz WAV vs live 113 passed.\n",count,minimum);
    return 0;
}
// Pan after resizing rows and changing time zoom; the data and playhead
// must not follow the viewport, and cancelling restores both axes.
bool viewPan(Window& w,TimelinePane& owner,QPoint start){
    const int tick=w.tick(),first=owner.page.first,base=owner.panAxis().value;
    auto middle=[&](QPoint p,QEvent::Type type){
        auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::MiddleButton;
        auto held=type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::MiddleButton;
        QMouseEvent e(type,p,owner.mapToGlobal(p),button,held,Qt::NoModifier);
        QApplication::sendEvent(&owner,&e);
    };
    middle(start,QEvent::MouseButtonPress);
    const auto to=start-QPoint(82,25);
    middle(to,QEvent::MouseMove);
    const bool moved=owner.page.first>first;
    key(owner,Qt::Key_Escape);
    middle(to,QEvent::MouseButtonRelease);
    return moved && owner.page.first==first && owner.panAxis().value==base && w.tick()==tick;
}
// Real corner buttons and their menus, not private calls to zoom/lane logic.
bool viewChoice(Button* key,const char* name,bool enabled=true){
    bool reached=false;
    QTimer::singleShot(0,key,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        auto* a=menu->findChild<QAction*>(name);
        reached=a && a->isEnabled()==enabled;
        if(reached && enabled){
            menu->setActiveAction(a);ui::key(*menu,Qt::Key_Return);
        }
        if(menu->isVisible())menu->close();
    });
    tap(key,key->rect().center());workflow::pump();
    // The offscreen plug-in does not reactivate the owner after QMenu.
    key->window()->activateWindow();key->parentWidget()->setFocus();workflow::pump();
    return reached;
}
int groupedEvents(){
    auto s=Song::blank(120);CHECK(s.activate(2));
    auto& t=s.tracks[2];
    auto binding=std::make_shared<AyBinding>();
    binding->firstKey=12;binding->lastKey=17;binding->glide=true;
    binding->id="test.ayaori.groups";binding->binarySha=std::string(64,'a');binding->state={0};
    t.ay.binding=binding;
    auto& notes=t.clips[0].notes;
    auto add=[&](int pitch,int group,bool target=false){
        Note n{s.nextId++,target?PPQ:0,target?PPQ:measure,pitch,100};
        n.colorGroup=group;n.slideNote=target;notes.push_back(n);
    };
    add(48,1);add(60,15);add(52,1,true);add(55,15,true);add(77,10,true);add(12,1);
    CHECK(s.valid());
    const auto seq=native::sequence(s,2,timeline(s,Rate));
    CHECK(seq.size()==8 && seq.front().kind==AY_ON && seq.front().value==12);
    int ons=0,offs=0,bends=0;
    for(const auto& e:seq){
        CHECK(e.lane==0);
        if(e.kind==AY_ON)++ons;
        else if(e.kind==AY_OFF)++offs;
        else{
            CHECK(e.kind==AY_GLIDE && e.frame==Rate/2 && e.duration==Rate/2);
            const auto held=std::find_if(seq.begin(),seq.end(),[&](const auto& k){
                return k.id==e.id && k.kind==AY_ON;
            });
            CHECK(held!=seq.end());
            CHECK((held->value==48 && e.value==52) || (held->value==60 && e.value==55));
            ++bends;
        }
    }
    CHECK(ons==3 && offs==3 && bends==2);
    s.minimumTicks=0;
    for(int test=0;test<4;++test){
        const bool legacy=test==3;
        const bool noteOff=test==0;
        const int copies=test==1?2:1;
        notes.clear();
        add(48,1);
        notes.front().length=noteOff?2*PPQ:measure;
        if(legacy)notes.front().slides.push_back({PPQ,2*PPQ,50});
        else{add(50,1,true);notes.back().length=2*PPQ;}
        const int source=test==1?2*PPQ:measure;
        t.placements[0]={source,noteOff?measure:2*PPQ*copies,-1};
        CHECK(s.valid());
        const auto list=native::sequence(s,2,timeline(s,Rate));
        CHECK(list.size()==size_t(copies*3));
        for(int p=0;p<copies;++p){
            const auto& on=list[p*3];const auto& bend=list[p*3+1];const auto& off=list[p*3+2];
            CHECK(on.kind==AY_ON && bend.kind==AY_GLIDE && off.kind==AY_OFF);
            CHECK(on.id==bend.id && bend.id==off.id);
            CHECK(bend.frame-on.frame==Rate/2 && off.frame-bend.frame==Rate/2);
            CHECK(bend.duration==uint32_t(legacy?Rate/2:Rate));
            if(p)CHECK(list[p*3-1].id!=on.id && list[p*3-1].frame==on.frame);
        }
        if(test==0 || test==2){
            // After the held voice ends the BPM jumps from 120 to 60.
            // Check both the in-song map and a clipped song-end boundary.
            CHECK(s.create(Tempo));
            s.automation.back().keys={{0,120,true},{2*PPQ,60,true}};
            if(test==0)s.automation.back().keys.push_back({measure,60,true});
            CHECK(s.valid());
            const auto mapped=native::sequence(s,2,timeline(s,Rate));
            CHECK(mapped.size()==3 && mapped[1].duration==Rate*3/2);
            s.automation.clear();
        }
    }
    return 0;
}
bool colorChoice(Window& w,int group,bool apply=false,bool keyboard=false){
    auto* b=w.colorKey;
    bool reached=false;
    QTimer::singleShot(0,b,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        auto* choice=menu->findChild<QToolButton*>(QString("groupChoice%1").arg(group+1));
        reached=choice && choice->isVisible() && choice->isEnabled();
        if(reached){
            if(keyboard){
                choice->setFocus(Qt::TabFocusReason);
                key(*choice,Qt::Key_Return,apply?Qt::ShiftModifier:Qt::NoModifier);
            }else{
                const auto p=choice->rect().center();
                drag(choice,p,p,apply?Qt::ShiftModifier:Qt::NoModifier);
            }
        }
        if(menu->isVisible())menu->close();
    });
    tap(b,b->rect().center());
    w.activateWindow();w.roll->setFocus();workflow::pump();
    return reached && w.roll->colorGroup==group;
}
int groupsWorkflow(Window& w,const QString& dir){
    using workflow::pump;
    auto fixture=Song::blank();
    CHECK(fixture.activate(2));fixture.tracks[2].generator=2;
    w.load(std::move(fixture));refocus(w);
    w.select(2,0);refocus(w);key(w,Qt::Key_F7);
    auto* r=w.roll;
    CHECK(r->isVisible() && w.colorKey->isVisible() && !w.history.canUndo());
    auto pt=[&](int step,int pitch){return r->noteRect({0,step*Step,Step,pitch,0}).center();};
    auto draw=[&](int first,int end,int pitch){
        auto start=pt(first,pitch);
        drag(r,start,{r->xAt(end*Step),start.y()});
    };
    CHECK(colorChoice(w,1) && !w.history.canUndo());
    key(*r,Qt::Key_B);draw(0,8,55);
    CHECK(w.clip().notes.size()==1 && w.clip().notes[0].colorGroup==1);
    const auto one=w.song;
    CHECK(colorChoice(w,15,false,true) && w.song==one);
    draw(0,8,67);
    CHECK(w.clip().notes.size()==2 && w.clip().notes[1].colorGroup==15);
    key(*r,Qt::Key_S);CHECK(r->tool==Roll::Glide);
    draw(2,6,63);
    CHECK(w.clip().notes.size()==3 && w.clip().notes[2].slideNote);
    CHECK(colorChoice(w,1));
    draw(2,6,59);
    CHECK(w.clip().notes.size()==4 && w.clip().notes[3].slideNote);
    CHECK(w.clip().notes[3].colorGroup==1 && w.clip().notes[2].colorGroup==15);
    CHECK(r->hoverText(pt(3,59)).contains("Group 2"));
    const auto two=w.song;
    // A pure pitch target is enough to rule out MIDI Out, even without
    // extra panning or cents. Do not lose the old notes or create an undo.
    w.install({"midi-out","MIDI Out","Routing",{},{},Role::Instrument,Device::MidiOut,{}},2);
    CHECK(w.song==two && w.status->text().contains("MIDI Out needs plain notes"));
    auto plan=compile(two);
    CHECK(plan.events.size()==4 && plan.tones.size()==2);
    for(const auto& n:plan.tones){
        CHECK(n.glide && n.glide->segments.size()==1);
        CHECK(std::abs(n.glide->segments[0].ratioEnd-std::exp2((n.pitch==55?4.:-4.)/12.))<1e-8);
    }
    key(*r,Qt::Key_V);
    tap(r,pt(3,59));CHECK(r->selected==w.clip().notes[3].id);
    CHECK(colorChoice(w,5,true) && w.clip().notes[3].colorGroup==5);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==two);
    // Touch and keyboard users get the same operation without Shift.
    tap(r,pt(3,59));CHECK(colorChoice(w,6) && w.song==two);
    bool applied=false;
    QTimer::singleShot(0,w.colorKey,[&]{
        auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if(!menu)return;
        auto* button=menu->findChild<QPushButton*>("applyNoteGroup");
        applied=button && button->isVisible() && button->isEnabled();
        if(applied)tap(button,button->rect().center());
        if(menu->isVisible())menu->close();
    });
    tap(w.colorKey,w.colorKey->rect().center());
    w.activateWindow();r->setFocus();pump();
    CHECK(applied && w.clip().notes[3].colorGroup==6 && w.clip().notes[0].colorGroup==1);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==two);
    // Standalone targets have their own properties and may fade to silence,
    // without setting the next attack to velocity zero.
    const auto attackVelocity=r->velocity;
    bool changed=false;
    QTimer::singleShot(0,&w,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d)return;
        auto* level=d->findChild<QSpinBox*>("noteVelocity");
        auto* fine=d->findChild<QSpinBox*>("noteFine");
        auto* pan=d->findChild<QSpinBox*>("notePan");
        changed=level && fine && pan && level->minimum()==0 && level->accessibleName()=="Target level" &&
                d->windowTitle().contains("Group 2");
        if(changed){level->setValue(0);fine->setValue(-7);pan->setValue(88);d->accept();}
        else d->reject();
    });
    sendMouse(r,pt(3,59),QEvent::MouseButtonDblClick);
    w.activateWindow();r->setFocus();pump();
    CHECK(changed && w.clip().notes[3].velocity==0 && w.clip().notes[3].fine==-7);
    CHECK(w.clip().notes[3].pan==88 && r->velocity==attackVelocity);
    CHECK(w.clip().notes[2]==two.tracks[2].clips[0].notes[2]);
    CHECK(decode(encode(w.song))==w.song && compile(w.song).events.size()==4);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==two);
    tap(r,pt(3,59));CHECK(!colorChoice(w,15,true));
    CHECK(w.song==two); // overlapping targets cannot silently steal a voice
    r->setFocus();key(*r,Qt::Key_A,Qt::ControlModifier);
    key(*r,Qt::Key_D,Qt::ControlModifier);
    CHECK(w.clip().notes.size()==8);
    CHECK(compile(w.song).events.size()==8);
    for(int i=0;i<4;++i){
        auto a=w.clip().notes[i],b=w.clip().notes[i+4];
        CHECK(b.tick-a.tick==8*Step && a.id!=b.id);
        CHECK(a.colorGroup==b.colorGroup && a.slideNote==b.slideNote);
    }
    CHECK(w.grab().save(dir+"/Groups-double.png"));
    auto copy=w.song;
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==two);
    key(*r,Qt::Key_Y,Qt::ControlModifier);CHECK(w.song==copy);
    auto path=dir+"/Groups.ayaori";
    CHECK(w.saveAs(path));w.newProject();w.openFile(path);refocus(w);CHECK(w.song==copy);
    w.select(2,0);refocus(w);key(w,Qt::Key_F7);
    CHECK(r->isVisible());
    const auto normal=w.prefs;
    auto touch=normal;touch.touch=true;
    w.applyPreferences(touch);w.resize(820,512);pump();
    auto* bar=w.tools->parentWidget();
    for(auto* child:bar->findChildren<QWidget*>()){
        if(!child->isVisible() || (!dynamic_cast<Button*>(child) && !qobject_cast<QComboBox*>(child)))continue;
        const auto bounds=QRect(child->mapTo(bar,QPoint()),child->size());
        CHECK(child->height()>=44 && bar->rect().contains(bounds) && bar->childAt(bounds.center())==child);
        CHECK(child->parentWidget()->rect().contains(child->geometry()));
    }
    CHECK(w.colorKey->width()>=44 && w.slide->isVisible() && w.phraseTitle->width()>=84);
    CHECK(w.grab().save(dir+"/Groups-touch.png"));
    auto checkPicker=[&](bool touch){
        bool seen=false;
        QTimer::singleShot(0,w.colorKey,[&]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!menu)return;
            auto* apply=menu->findChild<QPushButton*>("applyNoteGroup");
            auto hit=[&](QWidget* child){
                if(!child || !child->isVisible())return false;
                const auto bounds=QRect(child->mapTo(menu,QPoint()),child->size());
                return menu->rect().contains(bounds) && menu->childAt(bounds.center())==child;
            };
            seen=hit(apply) && !apply->isEnabled() && apply->height()>=(touch?44:30)
                && menu->grab().save(dir+(touch?"/Groups-picker.png":"/Groups-picker-desktop.png"));
            for(int i=1;i<=16;++i){
                auto* cell=menu->findChild<QToolButton*>(QString("groupChoice%1").arg(i));
                seen=seen && hit(cell) && cell->width()==(touch?44:40) && cell->height()==(touch?44:36);
            }
            menu->close();
        });
        tap(w.colorKey,w.colorKey->rect().center());
        return seen && w.song==copy;
    };
    CHECK(checkPicker(true));
    CHECK(colorChoice(w,15) && w.song==copy);
    w.applyPreferences(normal);w.resize(1440,900);pump();
    CHECK(checkPicker(false));
    w.newProject();refocus(w);
    return 0;
}
int viewControls(Window& w,const QString& dir){
    using workflow::pump;
    auto fixture=Song::blank();
    CHECK(fixture.activate(2)&&fixture.activate(0));
    fixture.tracks[2].clips[0].notes={{fixture.nextId++,0,4*Step,61,97},
                                      {fixture.nextId++,4*Step,4*Step,68,95}};
    fixture.scaleRoot=1;fixture.scaleMode=1;fixture.scaleSnap=true;
    w.load(std::move(fixture));refocus(w);
    const auto song=std::make_unique<Song>(w.song);
    auto* a=w.arrange;auto* r=w.roll;
    const auto visible=a->page.length;
    const auto h=a->lineHeight();
    CHECK(viewChoice(a->viewKey,"rowsTaller") && a->lineHeight()>h && a->page.length==visible);
    CHECK(viewChoice(a->viewKey,"timeIn") && a->page.length<visible && a->lineHeight()>h);
    CHECK(viewPan(w,*a,{a->left()+a->span()/2,a->head()+26}));
    CHECK(viewChoice(a->viewKey,"timeOut") && a->page.length==visible);
    CHECK(viewChoice(a->viewKey,"rowsReset") && a->lineHeight()==h);
    CHECK(!w.history.canUndo() && *song==w.song);
    w.select(2,0);refocus(w);key(w,Qt::Key_F7);CHECK(r->isVisible());
    const auto oldRows=r->rows,length=r->page.length;
    CHECK(viewChoice(r->viewKey,"rowsTaller") && r->rows<oldRows && r->page.length==length);
    CHECK(viewChoice(r->viewKey,"timeIn") && r->page.length<length && r->rows<oldRows);
    CHECK(viewPan(w,*r,r->gridRect().center()));
    CHECK(viewChoice(r->viewKey,"timeFit") && r->page.first==0);
    CHECK(viewChoice(r->viewKey,"rowsReset") && r->rows==oldRows);
    CHECK(!w.history.canUndo() && *song==w.song);
    const auto normal=r->gridRect();
    CHECK(viewChoice(r->viewKey,"laneHeight") && r->tallLane && r->gridRect().height()<normal.height());
    CHECK(viewChoice(r->viewKey,"lanePan") && r->lane==Roll::NoteLane::Pan);
    const int x=r->noteRect(w.clip().notes[0]).left()+3;
    auto handle=[&]{return QPoint(x,r->laneY(w.clip().notes[0]));};
    const int zero=handle().y();
    drag(r,handle(),{x,zero-25});
    CHECK(w.clip().notes[0].pan>0 && w.clip().notes[0].fine==0 && w.clip().notes[0].velocity==97);
    CHECK(w.grab().save(dir+"/Lane-pan.png"));
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(*song==w.song && !w.history.canUndo());
    CHECK(viewChoice(r->viewKey,"laneFine") && r->lane==Roll::NoteLane::Fine);
    drag(r,handle(),{x,zero+17},Qt::ShiftModifier);
    CHECK(w.clip().notes[0].fine==-17 && w.clip().notes[0].pan==0 && w.clip().notes[0].velocity==97);
    CHECK(r->hoverText(handle()).contains("-17 ct"));
    key(*r,Qt::Key_Z,Qt::ControlModifier);
    CHECK(*song==w.song && !w.history.canUndo());
    sendMouse(r,handle(),QEvent::MouseButtonPress);
    sendMouse(r,{x,zero-35},QEvent::MouseMove);
    key(*r,Qt::Key_Escape);
    sendMouse(r,{x,zero-35},QEvent::MouseButtonRelease);
    CHECK(*song==w.song && !w.history.canUndo());
    CHECK(viewChoice(r->viewKey,"laneToggle") && !r->velocityLane);
    CHECK(viewChoice(r->viewKey,"laneHeight") && !r->tallLane && r->velocityLane);
    CHECK(r->gridRect()==normal);
    w.select(0,0);pump();
    CHECK(r->lane==Roll::NoteLane::Velocity && viewChoice(r->viewKey,"lanePan",false));
    CHECK(viewChoice(r->viewKey,"laneFine",false));
    w.select(2,0);pump();
    auto notation=[&](NoteLabels labels,bool accept){
        bool shown=false;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* field=dialog->findChild<QComboBox*>("noteLabels");
            if(!field || !field->isVisible()){dialog->reject();return;}
            field->setCurrentIndex(int(labels));shown=true;
            if(accept)dialog->accept();else dialog->reject();
        });
        w.settings(SettingsPage::Editing);w.activateWindow();r->setFocus();pump();
        return shown && !w.history.canUndo() && *song==w.song;
    };
    const auto spelling=r->pitchName(61);
    constexpr const char* sharp[]{"C","C♯","D","D♯","E","F","F♯","G","G♯","A","A♯","B"};
    constexpr const char* flat[]{"C","D♭","D","E♭","E","F","G♭","G","A♭","A","B♭","B"};
    for(int midi=LowestKey;midi<=HighestKey;++midi){
        const auto octave=QString::number(midi/12-1);
        CHECK(pitchLabel(midi,NoteLabels::Sharps)==sharp[midi%12]+octave);
        CHECK(pitchLabel(midi,NoteLabels::Flats)==flat[midi%12]+octave);
    }
    CHECK(notation(NoteLabels::Flats,false) && r->pitchName(61)==spelling);
    CHECK(notation(NoteLabels::Flats,true) && r->pitchName(61)=="D♭4");
    CHECK(readPreferences(w.settingsPath).noteLabels==NoteLabels::Flats);
    CHECK(w.scaleRoot->currentText()=="D♭" && w.song.scaleRoot==1 && w.song.scaleSnap);
    CHECK(r->hoverText(r->noteRect(w.clip().notes[0]).center()).startsWith("D♭4"));
    CHECK(notation(NoteLabels::Sharps,true) && r->pitchName(61)=="C♯4");
    CHECK(w.scaleRoot->currentText()=="C♯");
    CHECK(notation(NoteLabels::Automatic,true) && r->pitchName(61)==spelling);
    w.newProject();refocus(w);
    return 0;
}

int melodicMotif(Window& w){
    using workflow::pump;
    auto fixture=Song::blank();
    CHECK(fixture.activate(2));
    auto& track=fixture.tracks[2];
    track.clips[0].notes={{fixture.nextId++,0,4*Step,60,101,{{Step,2*Step,63,28,21,75}},-18,40},
                          {fixture.nextId++,0,3*Step,67,92,{},14,-40},
                          {fixture.nextId++,6*Step,2*Step,71,108}};
    track.placements[0]={8*Step,8*Step,-1};
    CHECK(fixture.valid());
    w.load(std::move(fixture));refocus(w);
    key(w,Qt::Key_F7);
    auto* r=w.roll;
    const auto& channel=w.song.tracks[2];
    const auto before=channel;
    CHECK(w.track==2 && !w.slot && r->isVisible());
    CHECK(w.duplicateAction->isEnabled() && !w.duplicateNotesAction->isEnabled());
    key(*r,Qt::Key_D,Qt::ControlModifier);
    CHECK(channel==before && !w.history.canUndo());
    key(*r,Qt::Key_A,Qt::ControlModifier);
    CHECK(r->chosenNotes().size()==3);
    w.tempo->setFocus();
    key(*w.tempo,Qt::Key_D,Qt::ControlModifier);
    CHECK(channel==before && !w.history.canUndo());
    r->setFocus();pump();
    key(*r,Qt::Key_D,Qt::ControlModifier);
    CHECK(w.clip().notes.size()==6 && channel.placements[0].length>=16*Step);
    CHECK(r->chosenNotes().size()==3 && channel.clips[1].notes.empty());
    for(int i=0;i<3;++i){
        auto expected=before.clips[0].notes[i];
        const auto& n=w.clip().notes[3+i];
        CHECK(expected.id!=n.id && r->chosen(n.id));
        expected.id=n.id;
        expected.tick+=8*Step;
        CHECK(n==expected); // Includes expression and the nested slide.
    }
    CHECK(!checkNoteRender(w,2,8*Step));
    key(*r,Qt::Key_Z,Qt::ControlModifier);
    CHECK(channel==before && !w.history.canUndo());
    // A linked source cannot silently lose its repeat, or turn the final
    // selected note into a partial copy outside the source range.
    w.edit([&]{w.song.tracks[2].placements[0].length=16*Step;});
    const auto linked=channel;
    const auto nextId=w.song.nextId;
    key(*r,Qt::Key_A,Qt::ControlModifier);
    key(*r,Qt::Key_D,Qt::ControlModifier);
    CHECK(channel==linked && w.song.nextId==nextId && w.status->isVisible());
    key(*r,Qt::Key_Z,Qt::ControlModifier);
    CHECK(channel==before && !w.history.canUndo());
    key(w,Qt::Key_F6);CHECK(w.mode==View::Arrange);
    key(w,Qt::Key_D,Qt::ControlModifier);
    CHECK(w.slot==1 && w.clip().notes.size()==3);
    key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(channel==before && !w.history.canUndo());
    w.newProject();refocus(w);
    return 0;
}

// Drives the actual Piano Roll surface and shortcuts. B is occupied; a
// note-level duplicate must address A and cannot rely on clip duplication.
int motifSelection(Window& w,const QString& dir){
    using workflow::pump;
    auto fixture=Song::blank();
    CHECK(fixture.activate(0));
    auto& a=fixture.tracks[0].clips[0].notes;
    for(auto [cell,key]:{std::pair{2,36},{4,38},{6,42},{6,36},{38,43}})
        a.push_back({fixture.nextId++,cell*Step,Step,key,91+cell/2});
    const auto before=a;
    fixture.tracks[0].clips[1].notes={{fixture.nextId++,0,Step,42,99}};
    w.load(std::move(fixture));refocus(w);
    key(w,Qt::Key_F7);
    auto* r=w.roll;
    key(*r,Qt::Key_V);
    CHECK(r->isVisible() && r->tool==Roll::Select);
    auto cell=[&](int i,int pitch){return r->noteRect({0,i*Step,Step,pitch,96}).center();};
    const auto left=cell(1,43),right=cell(7,35);
    const auto changed=[&]{return w.clip().notes!=before;};
    const auto other=w.song.tracks[0].clips[1];
    CHECK(!w.duplicateAction->isEnabled() && !w.duplicateNotesAction->isEnabled());
    key(*r,Qt::Key_D,Qt::ControlModifier);CHECK(!changed() && !w.history.canUndo());
    const auto empty=r->grab().toImage();
    sendMouse(r,left,QEvent::MouseButtonPress);
    sendMouse(r,right,QEvent::MouseMove);pump();
    CHECK(r->marquee && !changed() && r->grab().toImage()!=empty);
    CHECK(w.grab().save(dir+"/Select-motif.png"));
    key(*r,Qt::Key_Escape);
    sendMouse(r,right,QEvent::MouseButtonRelease);
    CHECK(!r->marquee && !changed() && r->selected<0);
    for(bool reverse:{true,false}){
        drag(r,reverse?right:left,reverse?left:right);
        CHECK(!changed() && r->chosenNotes().size()==4 && !w.history.canUndo());
        CHECK(w.duplicateNotesAction->isEnabled());
    }
    drag(r,cell(37,44),cell(39,42),Qt::ShiftModifier);
    CHECK(!changed() && r->chosenNotes().size()==5 && !w.history.canUndo());
    key(*r,Qt::Key_B);
    drag(r,left,right,Qt::ControlModifier);
    CHECK(!changed() && r->chosenNotes().size()==4 && !w.history.canUndo());
    for(int repeat=1;repeat<=2;++repeat){
        key(*r,Qt::Key_D,Qt::ControlModifier);
        CHECK(!w.slot && w.song.tracks[0].clips[1]==other);
        CHECK(w.clip().notes.size()==before.size()+repeat*4 && r->chosenNotes().size()==4);
        for(int i=0;i<4;++i){
            const auto& n=w.clip().notes[before.size()+(repeat-1)*4+i];
            auto expected=before[i];
            CHECK(expected.id!=n.id && r->chosen(n.id));
            expected.tick+=repeat*5*Step;
            expected.id=n.id;
            CHECK(n==expected);
        }
    }
    CHECK(w.grab().save(dir+"/Duplicate-motif.png"));
    key(*r,Qt::Key_Z,Qt::ControlModifier);
    CHECK(w.clip().notes.size()==before.size()+4);
    key(*r,Qt::Key_Z,Qt::ControlModifier);
    CHECK(!changed() && !w.history.canUndo());
    key(*r,Qt::Key_A,Qt::ControlModifier);
    CHECK(r->chosenNotes().size()==before.size());
    key(*r,Qt::Key_Delete);
    CHECK(w.clip().notes.empty() && w.song.tracks[0].clips[1]==other);
    key(*r,Qt::Key_Z,Qt::ControlModifier);
    CHECK(!changed() && !w.history.canUndo());
    drag(r,cell(2,36),cell(12,36),Qt::ControlModifier);
    CHECK(w.clip().notes.size()==before.size()+1 && w.clip().notes.back().tick==12*Step);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed());
    drag(r,right,left,Qt::ControlModifier);
    drag(r,cell(2,36),cell(12,36),Qt::ControlModifier);
    CHECK(w.clip().notes.size()==before.size()+4 && r->chosenNotes().size()==4);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed());
    drag(r,right,left,Qt::ControlModifier);
    key(*r,Qt::Key_C,Qt::ControlModifier);w.seek(8*Step);key(*r,Qt::Key_V,Qt::ControlModifier);
    CHECK(w.clip().notes.size()==before.size()+4 && r->chosenNotes().size()==4);
    CHECK(w.clip().notes[before.size()].tick==8*Step);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed());
    // Group arrows, pointer drag and cut apply to the motif, not B or
    // unselected notes. A cancelled gesture must not change the original.
    drag(r,right,left,Qt::ControlModifier);
    key(*r,Qt::Key_Right);
    CHECK(w.clip().notes.size()==before.size() && w.clip().notes.back()==before.back());
    for(int i=0;i<4;++i)CHECK(w.clip().notes[i].tick==before[i].tick+Step);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed());
    drag(r,right,left,Qt::ControlModifier);
    sendMouse(r,cell(2,36),QEvent::MouseButtonPress);
    sendMouse(r,cell(16,36),QEvent::MouseMove);
    key(*r,Qt::Key_Escape);
    sendMouse(r,cell(16,36),QEvent::MouseButtonRelease);
    CHECK(!changed() && !w.history.canUndo() && r->chosenNotes().size()==4);
    drag(r,cell(2,36),cell(16,37));
    for(int i=0;i<4;++i)CHECK(w.clip().notes[i].tick==before[i].tick+14*Step &&
                              w.clip().notes[i].pitch==before[i].pitch+1);
    CHECK(w.clip().notes.back()==before.back() && w.song.tracks[0].clips[1]==other);
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed());
    drag(r,right,left,Qt::ControlModifier);
    key(*r,Qt::Key_X,Qt::ControlModifier);
    CHECK(w.clip().notes.size()==1 && w.clip().notes.front()==before.back());
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed());
    // A landing collision must reject the entire edit, not just one voice.
    w.edit([&]{w.clip().notes.push_back({w.song.nextId++,9*Step,Step,38,64});});
    const auto blocked=w.clip();
    drag(r,right,left,Qt::ControlModifier);
    key(*r,Qt::Key_D,Qt::ControlModifier);
    CHECK(w.clip()==blocked && w.status->isVisible());
    drag(r,cell(2,36),cell(7,36),Qt::ControlModifier);
    CHECK(w.clip()==blocked && r->chosenNotes().size()==4 && w.status->isVisible());
    key(*r,Qt::Key_Z,Qt::ControlModifier);CHECK(!changed() && !w.history.canUndo());
    // Editing a text field must not select or duplicate notes underneath.
    tap(r,cell(21,46),Qt::RightButton);
    r->selectNotes({});
    w.tempo->setFocus();
    key(*w.tempo,Qt::Key_A,Qt::ControlModifier);
    CHECK(r->selected<0 && !changed());
    w.newProject();refocus(w);
    return 0;
}
int editSelections(Window& w,const QString& dir){
    using workflow::pump;
    auto fixture=Song::blank();
    CHECK(fixture.activate(0)&&fixture.activate(1)&&fixture.activate(2));
    for(int t=0;t<2;++t){
        auto& tr=fixture.tracks[t];
        tr.placements[0]={measure,measure,PPQ};
        tr.clips[0].notes.push_back({fixture.nextId++,0,Step,44+t,90});
    }
    w.load(fixture);refocus(w);
    auto* a=w.arrange;
    CHECK(w.mode==View::Arrange && a->isVisible() && a->selectClips->isVisible());
    const auto at=[&](int t,int beat){return QPoint(a->xAt(beat*PPQ),a->band(a->rowFor(t)).center().y());};
    auto p=at(0,2),q=at(1,2);
    tap(a,p);
    CHECK(a->clips.size()==1 && !w.history.canUndo());
    drag(a,q,q,Qt::ControlModifier);
    CHECK(a->clips.size()==2 && !w.history.canUndo());
    drag(a,p,p,Qt::ShiftModifier);
    CHECK(a->clips.size()==1 && a->clips[0].track==1);
    drag(a,p,at(1,4),Qt::ControlModifier);
    CHECK(a->clips.size()==2 && !w.history.canUndo());
    CHECK(w.grab().save(dir+"/Arrangement-selection.png"));
    // The entire group moves as one transaction, including across tracks.
    drag(a,p,at(0,4));
    CHECK(w.song.tracks[0].start(0)==3*PPQ && w.song.tracks[1].start(0)==3*PPQ);
    CHECK(a->clips.size()==2 && w.history.canUndo());
    key(*a,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==fixture && !w.history.canUndo());
    tap(a,at(1,8));CHECK(a->clips.empty());
    tap(a->selectClips,a->selectClips->rect().center());
    CHECK(a->selectClips->isChecked());
    drag(a,at(0,0),at(1,6));CHECK(a->clips.size()==2);
    drag(a,p,at(1,3));
    CHECK(w.song.tracks[0].clips[0].notes.empty());
    for(int t=1;t<=2;++t){
        CHECK(w.song.tracks[t].start(0)==2*PPQ);
        CHECK(w.song.tracks[t].clips[0]==fixture.tracks[t-1].clips[0]);
    }
    key(*a,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==fixture && !w.history.canUndo());
    key(*a,Qt::Key_A,Qt::ControlModifier);CHECK(a->clips.size()==2);
    sendMouse(a,p,QEvent::MouseButtonPress);sendMouse(a,at(1,5),QEvent::MouseMove);
    CHECK(a->groupMove && w.song==fixture);
    key(*a,Qt::Key_Escape);sendMouse(a,q,QEvent::MouseButtonRelease);
    CHECK(!a->groupMove && w.song==fixture && !w.history.canUndo());
    key(*a,Qt::Key_A,Qt::ControlModifier);
    key(*a,Qt::Key_Delete);
    CHECK(w.song.tracks[0].clips[0].notes.empty() && w.song.tracks[1].clips[0].notes.empty());
    CHECK(w.song.retainedPatterns.size()==2);
    key(*a,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==fixture && !w.history.canUndo());
    tap(a->selectClips,a->selectClips->rect().center());CHECK(!a->selectClips->isChecked());
    tap(a,at(1,8));
    drag(a,p,at(2,3));
    CHECK(w.song.tracks[0].clips[0].notes.empty() && w.song.tracks[2].clips[0]==fixture.tracks[0].clips[0]);
    CHECK(w.song.tracks[2].start(0)==2*PPQ);
    key(*a,Qt::Key_Z,Qt::ControlModifier);CHECK(w.song==fixture && !w.history.canUndo());
    w.newProject();refocus(w);return 0;
}
int fineGridDrums(Window& w){
    auto song=Song::blank();
    CHECK(song.activate(0)&&song.activate(1));
    w.load(std::move(song));refocus(w);
    auto* r=w.roll;
    key(w,Qt::Key_F7);
    CHECK(r->isVisible());
    key(*r,Qt::Key_B);
    auto stepAt=[&](int step,int pitch=42){
        return r->noteRect({0,step*Step,Step,pitch,96}).center();
    };
    auto grid=[&](int index){
        auto* field=w.gridSnap;
        tap(field,field->rect().center());
        auto* list=field->view();
        if(!list->isVisible())return false;
        key(*list,Qt::Key_Home);
        for(int i=0;i<index;++i)key(*list,Qt::Key_Down);
        key(*list,Qt::Key_Return);
        r->setFocus();workflow::pump();
        return !list->isVisible() && field->currentIndex()==index;
    };
    // The popup is the actual desktop selector. Beat/bar and whole/half
    // values are independent from fine drag and exact event durations.
    CHECK(grid(2) && r->snapTicks()==PPQ);
    CHECK(grid(3) && r->snapTicks()==2*PPQ);
    tap(r,stepAt(9));
    CHECK(w.clip().notes.size()==1 && w.clip().notes.back().tick==8*Step && w.clip().notes.back().length==2*PPQ);
    CHECK(grid(4) && r->snapTicks()==4*PPQ);
    CHECK(grid(5) && r->snapTicks()==PPQ);
    CHECK(grid(6) && r->snapTicks()==measure);
    CHECK(grid(7) && r->snapTicks()==Step/2);
    CHECK(grid(8) && r->snapTicks()==Step/4);
    CHECK(grid(9) && r->snapTicks()==Step/8);
    CHECK(grid(10) && r->snapTicks()==1);
    const auto free=stepAt(20,44)+QPoint(2,0);
    tap(r,free);
    CHECK(w.clip().notes.size()==2 && w.clip().notes.back().tick%Step!=0);
    const auto freeNote=w.clip().notes.back();
    const auto rect=r->noteRect(freeNote);
    const QPoint trim(rect.right()-1,rect.center().y());
    CHECK(grid(0));
    drag(r,trim,trim+QPoint(5,0),Qt::AltModifier);
    CHECK(w.clip().notes.back().length>freeNote.length && w.clip().notes.back().length%Step!=0);
    int schema=0;CHECK(decode(encode(w.song),&schema)==w.song && schema==18);
    // Exact lengths can be set without changing snap, and do not round-trip
    // through grid columns. Ctrl-click adds/removes without duplicating.
    const auto edit=[&](int ticks){
        bool found=false;
        QTimer::singleShot(0,r,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* length=dialog->findChild<QSpinBox*>("noteLength");
            auto* quick=dialog->findChild<QComboBox*>("noteDuration");
            if(!length || !quick){dialog->reject();return;}
            if(int index=quick->findData(ticks);index>0){
                quick->setCurrentIndex(index);quick->activated(index);
            }else length->setValue(ticks);
            found=length->value()==ticks;dialog->accept();
        });
        sendMouse(r,r->noteRect(w.clip().notes.back()).center(),QEvent::MouseButtonDblClick);
        workflow::pump();return found && w.clip().notes.back().length==ticks;
    };
    CHECK(edit(PPQ*2) && edit(137) && r->snapTicks()==Step);
    CHECK(decode(encode(w.song),&schema)==w.song && schema==18);
    const auto firstNote=r->noteRect(w.clip().notes.front()).center();
    const auto lastNote=r->noteRect(w.clip().notes.back()).center();
    tap(r,firstNote);
    drag(r,lastNote,lastNote,Qt::ControlModifier);
    CHECK(r->chosenNotes().size()==2 && w.clip().notes.size()==2);
    drag(r,firstNote,firstNote,Qt::ControlModifier);
    CHECK(r->chosenNotes().size()==1 && w.clip().notes.size()==2);
    auto fresh=Song::blank();CHECK(fresh.activate(0)&&fresh.activate(1));
    w.load(std::move(fresh));refocus(w);key(w,Qt::Key_F7);key(*r,Qt::Key_B);
    CHECK(grid(0) && r->snapTicks()==Step);
    for(int i=0;i<8;++i){
        tap(r,stepAt(2*i));
        CHECK(w.clip().notes.size()==size_t(i+1));
        const auto& n=w.clip().notes.back();
        CHECK(n.tick==2*i*Step && n.pitch==42 && n.length==Step);
    }
    CHECK(!checkNoteRender(w,8,2*Step));
    CHECK(grid(1) && r->snapTicks()==2*Step);
    tap(r,stepAt(16));CHECK(w.clip().notes.back().length==2*Step);
    CHECK(grid(0) && r->snapTicks()==Step);
    const auto tail=r->noteRect(w.clip().notes.back());
    const auto handle=QPoint(tail.right()-1,tail.center().y());
    drag(r,handle,handle+QPoint(r->xAt(3*Step)-r->xAt(0),0));
    CHECK(w.clip().notes.back().length==5*Step);
    tap(r,stepAt(24));CHECK(w.clip().notes.back().length==5*Step);
    w.select(1,0);workflow::pump();
    tap(r,stepAt(0,41));
    CHECK(w.clip().notes.size()==1 && w.clip().notes.front().length==4*Step);
    w.newProject();refocus(w);
    return 0;
}
int trimmedRepeat(Window& w,const QString& dir){
    // Load the historical drum voice directly: it need not be offered as
    // a new-project instrument. Perform the edits with real widget events.
    auto song=Song::blank(136);
    song.minimumTicks=0;
    CHECK(song.activate(0));
    w.load(std::move(song));refocus(w);
    auto* a=w.arrange;
    auto* r=w.roll;
    const auto at=[&](int t){return QPoint(a->xAt(t),a->cell(0,0).center().y());};
    const auto edge=[&]{return QPoint(a->cell(0,0).right()-1,a->cell(0,0).center().y());};
    sendMouse(a,at(PPQ),QEvent::MouseButtonDblClick);workflow::pump();
    CHECK(r->isVisible());
    tap(r,r->noteRect({0,0,Step,36,0}).center());
    tap(r,r->noteRect({0,2*PPQ,Step,38,0}).center());
    key(w,Qt::Key_F7);
    CHECK(w.clip().notes.size()==2);
    const auto original=w.clip();
    const auto& p=w.song.tracks[0].placements[0];
    drag(a,edge(),at(measure));
    CHECK(p.length==measure && p.source==ClipTicks);
    const auto cut=p;
    drag(a,edge(),at(2*measure));
    CHECK(p.length==2*measure && p.source==ClipTicks);
    drag(a,edge(),at(5*measure));
    CHECK(p.length==5*measure && p.source==ClipTicks);
    int attacks=0;
    forEachPlacedNote(w.song,0,[&](const Note&,int,int){++attacks;});
    CHECK(attacks==4);
    w.undo();w.undo();CHECK(p==cut);
    CHECK(adjust(w,at(PPQ),"repeatPattern",4));
    CHECK(p.length==ClipTicks && p.source==ClipTicks);
    w.undo();CHECK(p==cut);
    sendMouse(a,edge(),QEvent::MouseButtonPress);
    QMouseEvent move(QEvent::MouseMove,at(ClipTicks),a->mapToGlobal(at(ClipTicks)),
                     Qt::NoButton,Qt::LeftButton,Qt::ShiftModifier);
    QApplication::sendEvent(a,&move);
    CHECK(a->block && a->block->draft.source==measure && p==cut);
    key(*a,Qt::Key_Escape);
    sendMouse(a,at(ClipTicks),QEvent::MouseButtonRelease);
    CHECK(!a->block && p==cut);
    drag(a,edge(),at(ClipTicks),Qt::ShiftModifier);
    CHECK(p.source==measure && p.length==ClipTicks && w.clip()==original);
    const auto repeated=p;
    w.undo();CHECK(p==cut);
    w.undo(true);CHECK(p==repeated);
    w.undo();CHECK(adjust(w,at(PPQ),"repeatVisiblePattern",4));
    CHECK(p==repeated && w.clip()==original);
    const auto path=dir+"/Repeat.ayaori";
    CHECK(w.saveAs(path));
    w.newProject();w.openFile(path);refocus(w);
    CHECK(p==repeated && w.clip()==original && w.song.bpm==136);
    CHECK(w.grab().save(dir+"/Repeat.png"));
    ExportSpec spec;spec.encoding=Encoding::Pcm16;
    const auto output=pathOf(dir+"/Repeat.wav");
    exportSong(w.song,output,spec);
    const auto wav=readWav(output);
    CHECK(wav && wav->rate==Rate && wav->channels==2 && wav->frames()==w.clock.frame(ClipTicks));
    auto live=std::make_unique<Sound>(true);
    live->publish(compile(w.song));live->loop(false);CHECK(live->start());
    std::array<int,4> peaks{};
    std::array<float,2*257> played{};
    for(int pos=0,bar=0;pos<wav->frames();pos+=257){
        const int count=std::min(257,int(wav->frames())-pos);
        live->pull(played.data(),count);
        for(int i=0;i<count;++i){
            if(pos+i>=w.clock.frame((bar+1)*measure))++bar;
            for(int c=0;c<2;++c){
                const int sample=wav->pcm[(pos+i)*2+c];
                CHECK(std::abs(sample-quantize(played[i*2+c]))<=1);
                peaks[bar]=std::max(peaks[bar],std::abs(sample));
            }
        }
    }
    for(int peak:peaks)CHECK(peak>256);
    std::printf("Trimmed repeat, 136 BPM, 48 kHz, block 257, WAV peaks: %d %d %d %d\n",
                peaks[0],peaks[1],peaks[2],peaks[3]);
    // Hidden material survives the marker change. Restore it on the ruler.
    w.edit([&]{
        w.song.tracks[0].placements[0].source=ClipTicks;
        w.clip().notes.push_back({w.song.nextId++,2*measure,PPQ,36,96});
    });
    const auto withHidden=w.clip();
    drag(a,edge(),at(measure));
    drag(a,edge(),at(ClipTicks));
    CHECK(w.clip()==withHidden && p.source==ClipTicks);
    drag(a,edge(),at(measure));
    auto moveTo=[&](int tick,Qt::KeyboardModifiers modifiers){
        const auto pos=at(tick);
        QMouseEvent motion(QEvent::MouseMove,pos,a->mapToGlobal(pos),
                           Qt::NoButton,Qt::LeftButton,modifiers);
        QApplication::sendEvent(a,&motion);
    };
    // A changed modifier may arrive in the last move OR on release only.
    for(bool lastMove:{true,false}){
        sendMouse(a,edge(),QEvent::MouseButtonPress);
        moveTo(ClipTicks,Qt::ShiftModifier);
        CHECK(a->block && a->block->draft.source==measure && p==cut);
        moveTo(measure,Qt::ShiftModifier);
        CHECK(a->block && a->block->draft==cut && p==cut);
        moveTo(ClipTicks,Qt::ShiftModifier);
        CHECK(a->block && a->block->draft.source==measure && p==cut);
        if(lastMove){
            moveTo(ClipTicks,Qt::NoModifier);
            CHECK(a->block && a->block->draft.source==ClipTicks && p==cut);
        }
        sendMouse(a,at(ClipTicks),QEvent::MouseButtonRelease);
        CHECK(!a->block && p.source==ClipTicks && p.length==ClipTicks && w.clip()==withHidden);
        int hidden=0;
        forEachPlacedNote(w.song,0,[&](const Note& n,int,int){if(n.id==withHidden.notes.back().id)++hidden;});
        CHECK(hidden==1);
        w.undo();CHECK(p==cut && w.clip()==withHidden);
    }
    drag(a,edge(),at(ClipTicks),Qt::ShiftModifier);
    CHECK(w.clip()==withHidden && p.source==measure);
    sendMouse(a,at(PPQ),QEvent::MouseButtonDblClick);workflow::pump();
    sendMouse(r,{r->gridRect().right()-3,9},QEvent::MouseButtonDblClick);
    tap(r,{r->gridRect().right(),9},Qt::RightButton);
    CHECK(p.source==ClipTicks && w.clip()==withHidden);
    w.newProject();refocus(w);
    return 0;
}
int liveThumbnail(Window& w,const QString& dir,int passes){
    using workflow::pump;
    auto session=Song::blank();
    CHECK(session.activate(0));
    auto& track=session.tracks[0];
    track.placements[0]={measure,passes*measure};
    for(int tick:{Step,5*Step,10*Step})track.clips[0].notes.push_back({session.nextId++,tick,2*Step,36,90});
    track.clips[1].notes.push_back({session.nextId++,Step,2*Step,38,100});
    w.load(std::move(session));refocus(w);
    auto* a=w.arrange;
    auto* r=w.roll;
    sendMouse(a,{a->xAt(PPQ),a->cell(0,0).center().y()},QEvent::MouseButtonDblClick);pump();
    CHECK(r->isVisible() && !a->isVisible());
    auto* choice=w.viewMenu->findChild<QAction*>("splitPiano");
    CHECK(choice && choice->isCheckable() && !choice->isChecked());
    auto split=[&]{
        w.viewMenu->popup(w.mapToGlobal(QPoint(20,20)));pump();
        w.viewMenu->setActiveAction(choice);key(*w.viewMenu,Qt::Key_Return);
        w.activateWindow();r->setFocus();pump();
    };
    split();CHECK(choice->isChecked());
    CHECK(a->isVisible() && r->isVisible());
    const auto original=w.song;
    const auto note=[&](int i){return r->noteRect(w.clip().notes[i]).center();};
    auto passesImage=[&]{
        std::vector<QImage> images;
        for(int i=0;i<passes;++i){
            const auto body=a->cell(0,0);
            const int x=a->xAt(i*measure);
            images.push_back(a->grab({x,body.y(),a->xAt((i+1)*measure)-x,body.height()}).toImage());
        }
        return images;
    };
    const auto before=passesImage();
    const auto other=a->grab(a->cell(0,1)).toImage();
    // A grab by itself forces painting; also prove an update actually
    // arrives without a grab, a timer, playback or releasing the pointer.
    struct Watch final : QObject {
        int paints=0;
        bool eventFilter(QObject*,QEvent* e) override{
            if(e->type()==QEvent::Paint)++paints;
            return false;
        }
    } watch;
    a->installEventFilter(&watch);
    sendMouse(r,note(0),QEvent::MouseButtonPress,Qt::RightButton);pump();
    CHECK(watch.paints>0);
    CHECK(r->drag && r->drag->draft.notes.size()==2 && w.song==original);
    const auto partial=passesImage();
    CHECK(w.grab().save(dir+QString("/Erase-mid-stroke-%1.png").arg(passes)));
    for(int i=0;i<passes;++i)CHECK(before[i]!=partial[i]);
    sendMouse(r,note(1),QEvent::MouseMove,Qt::RightButton);pump();
    CHECK(r->drag && r->drag->draft.notes.size()==1 && w.song==original);
    const auto remaining=passesImage();
    for(int i=0;i<passes;++i)CHECK(partial[i]!=remaining[i]);
    CHECK(other==a->grab(a->cell(0,1)).toImage());
    key(*r,Qt::Key_Escape);
    sendMouse(r,note(1),QEvent::MouseButtonRelease,Qt::RightButton);pump();
    CHECK(!r->drag && w.song==original && passesImage()==before && !w.history.canUndo());
    key(*r,Qt::Key_E);
    watch.paints=0;
    sendMouse(r,note(0),QEvent::MouseButtonPress);
    for(int i=1;i<=64;++i)sendMouse(r,note(0)+(note(1)-note(0))*i/64,QEvent::MouseMove);
    CHECK(watch.paints==0);
    pump();CHECK(watch.paints>0 && watch.paints<64);
    CHECK(w.song==original && passesImage()==remaining);
    sendMouse(r,note(1),QEvent::MouseButtonRelease);pump();
    CHECK(!r->drag && w.clip().notes.size()==1 && passesImage()==remaining);
    key(w,Qt::Key_Z,Qt::ControlModifier);
    CHECK(w.song==original && passesImage()==before && !w.history.canUndo());
    key(*r,Qt::Key_B);
    key(w,Qt::Key_F6);CHECK(a->isVisible() && !r->isVisible());
    key(w,Qt::Key_F7);CHECK(a->isVisible() && r->isVisible());
    if(passes==4){
        const auto initial=w.prefs;
        auto touch=initial;touch.touch=true;
        w.applyPreferences(touch);w.resize(820,512);pump();
        CHECK(a->isVisible() && r->isVisible() && a->bottom()-a->head()>=a->lineHeight());
        // A bank can fit its parent while its child keys overlap. Check
        // controls themselves, immediately after changing density and once
        // nested layout requests have settled, not just the outer shell.
        auto accessible=[&](QWidget* bar){
            for(auto* child:bar->findChildren<QWidget*>()){
                if(!child->isVisible() || (!dynamic_cast<Button*>(child) &&
                                          !qobject_cast<QComboBox*>(child)))continue;
                const auto bounds=QRect(child->mapTo(bar,QPoint()),child->size());
                if(!bar->rect().contains(bounds) || !child->parentWidget()->rect().contains(child->geometry())
                        || bar->childAt(bounds.center())!=child){
                    std::fprintf(stderr,"Bad hitbox: %s (%s) at %d,%d %dx%d in %s %dx%d on rail %dx%d\n",
                        qPrintable(child->objectName()),qPrintable(child->accessibleName()),
                        bounds.x(),bounds.y(),bounds.width(),bounds.height(),
                        qPrintable(child->parentWidget()->objectName()),
                        child->parentWidget()->width(),child->parentWidget()->height(),
                        bar->width(),bar->height());
                    return false;
                }
            }
            return true;
        };
        auto checkBanks=[&]{return accessible(w.transport->parentWidget()) && accessible(w.tools->parentWidget());};
        const bool firstFrame=checkBanks();
        if(!firstFrame)w.grab().save(dir+"/Touch-first.png");
        for(int i=0;i<5;++i)pump();
        CHECK(checkBanks());
        auto viewAccessible=[](Button* button){
            auto* panel=button->parentWidget();
            return button->isVisible() && button->width()>=44 && button->height()>=44
                && panel->rect().contains(button->geometry())
                && panel->childAt(button->geometry().center())==button;
        };
        CHECK(viewAccessible(a->viewKey) && viewAccessible(r->viewKey));
        CHECK(!a->viewKey->geometry().intersects(a->addCurve->geometry()));
        CHECK(r->viewKey->geometry().right()<r->gridRect().left());
        CHECK(w.grab().save(dir+"/Erase-touch-820.png"));
        bool menuSeen=false;
        r->viewKey->setFocus(Qt::TabFocusReason);pump();
        QTimer::singleShot(0,r->viewKey,[&]{
            auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if(!menu)return;
            auto* names=menu->findChild<QAction*>("drumNames");
            if(!names || names->isVisible()){menu->close();return;}
            auto* last=menu->findChild<QAction*>("laneToggle");
            const auto row=last?menu->actionGeometry(last):QRect{};
            menuSeen=menu==r->viewKey->menu() && menu->grab().save(dir+"/View-menu-touch.png")
                && !row.isEmpty() && menu->rect().contains(row) && menu->height()<=512;
            if(menuSeen){
                menu->setActiveAction(last);key(*menu,Qt::Key_Return);
            }
            if(menu->isVisible())menu->close();
        });
        key(*r->viewKey,Qt::Key_Return);
        CHECK(menuSeen && !r->viewKey->menu()->isVisible() && !r->velocityLane);
        w.activateWindow();r->setFocus();pump();
        tap(r,{12,r->gridRect().bottom()+8});CHECK(r->velocityLane);
        CHECK(firstFrame);
        w.applyPreferences(initial);w.resize(1440,900);pump();
    }
    split();CHECK(!choice->isChecked() && r->isVisible() && !a->isVisible());
    key(w,Qt::Key_F7);
    w.newProject();refocus(w);
    return 0;
}
} // namespace
bool bounceAudioArrangement(Window& w,const QString& path){
    return bounce(w,path,false,0);
}
int timelineSmoke(const QString& dir){
    using namespace workflow;
    CHECK(!dir.isEmpty() && QDir().mkpath(dir));
    QTemporaryDir tmp;CHECK(tmp.isValid());
    const auto folder=tmp.filePath("Studio");CHECK(QDir().mkpath(folder));
    auto owner=std::make_unique<Window>(true,tmp.filePath("local.json"),folder);
    auto& w=*owner;auto* a=w.arrange;auto* r=w.roll;
    w.resize(1440,900);w.show();refocus(w);
    CHECK(!editSelections(w,dir));
    CHECK(!selectionBoundary(w));
    CHECK(!viewControls(w,dir));
    CHECK(!groupedEvents());
    CHECK(!groupsWorkflow(w,dir));
    CHECK(!melodicMotif(w));
    CHECK(!motifSelection(w,dir));
    CHECK(!fineGridDrums(w));
    CHECK(!trimmedRepeat(w,dir));
    CHECK(!liveThumbnail(w,dir,1));
    CHECK(!liveThumbnail(w,dir,4));
    CHECK(w.song.trackCount()==0 && a->isVisible() && a->horizontal->isVisible());
    CHECK(w.song.minimumTicks==0 && w.song.bpm==120);
    const auto row=[&]{return a->band(a->rowFor(0)).center().y();};
    const auto at=[&](int t){return QPoint(a->xAt(t),row());};
    auto openAt=[&](int t){
        if(!a->isVisible())return false;
        sendMouse(a,at(t),QEvent::MouseButtonDblClick);pump();
        return r->isVisible() && !a->isVisible() && w.track==0;
    };
    auto note=[&](int i,int pitch){tap(r,r->noteRect({0,i*Step,Step,pitch,0}).center());};
    CHECK(workflow::legacySource(w,"lead") && openAt(0));
    note(0,60);note(2,63);note(8,67);note(12,65);
    CHECK(w.clip().notes.size()==4 && w.song.endTick()==ClipTicks);
    key(w,Qt::Key_F7);CHECK(a->isVisible());
    CHECK(adjust(w,at(PPQ),"repeatPattern",32));
    const auto& tr=w.song.tracks[0];
    CHECK(tr.start(0)==0 && tr.end(0)==32*measure && tr.placements[0].source==ClipTicks);
    CHECK(a->page.first<=32*measure-1 && a->page.end()>=32*measure);
    CHECK(navigate(w,129) && w.song.endTick()==32*measure);
    CHECK(openAt(start(129)+PPQ) && w.slot==1 && r->passage().origin==start(129));
    note(0,60);note(2,63);note(4,67);note(6,70);note(12,68);note(16,65);note(20,63);note(24,60);
    CHECK(w.clip().notes.size()==8 && w.song.endTick()==132*measure);
    key(w,Qt::Key_F7);CHECK(a->isVisible());
    const auto savedA=tr.placements[0];
    CHECK(!w.duplicateAction->isEnabled()); // both occupied: never overwrite the other source
    const auto preTrim=tr.placements[1];
    drag(a,{a->cell(0,1).right()-1,row()},at(start(130)));
    CHECK(tr.end(1)==start(130) && tr.placements[1].source==ClipTicks);
    drag(a,{a->cell(0,1).right()-1,row()},at(start(133)));
    CHECK(tr.placements[1]==preTrim && w.clip().notes.size()==8);
    const auto savedB=tr.placements[1];
    const auto chords=tr.clips;
    drag(a,at(start(129)+PPQ),at(start(131)+PPQ));
    CHECK(tr.start(1)==start(131) && w.song.endTick()==134*measure && tr.clips==chords);
    w.undo();CHECK(tr.placements[1]==savedB);
    sendMouse(a,at(start(129)+PPQ),QEvent::MouseButtonPress);
    sendMouse(a,at(start(130)+PPQ),QEvent::MouseMove);key(*a,Qt::Key_Escape);
    sendMouse(a,at(start(130)+PPQ),QEvent::MouseButtonRelease);
    CHECK(!a->block && tr.placements[1]==savedB);
    CHECK(adjust(w,at(start(129)+PPQ),"movePattern",28));
    CHECK(tr.placements[1]==savedB && tr.placements[0]==savedA);
    CHECK(adjust(w,at(start(129)+PPQ),"movePattern",193));
    CHECK(tr.start(1)==start(193) && w.song.endTick()==196*measure);
    CHECK(adjust(w,at(start(193)+PPQ),"movePattern",129));
    CHECK(tr.placements[1]==savedB && tr.clips==chords);
    CHECK(navigate(w,129));
    auto edge=a->cell(0,1).right()-1;
    drag(a,{edge,row()},at(start(135)));
    CHECK(tr.end(1)==start(135) && tr.placements[1].source==ClipTicks && w.song.endTick()==134*measure);
    CHECK(openAt(start(134)) && r->passage().origin==start(133) && r->passage().index==2);
    key(w,Qt::Key_F7);
    auto ruler=[&](int t){return QPoint(a->xAt(t),a->head()-8);};
    drag(a,ruler(start(129)),ruler(start(131)),Qt::ControlModifier);
    CHECK((w.song.cycle==Cycle{start(129),start(131)}) && w.sound.looping() && w.tick()==start(129));
    int id=w.placeAutomation({Param::Gain,1},0,start(129),start(137));
    CHECK(id && w.song.endTick()==136*measure);
    auto* gain=w.song.clipById(id);CHECK(gain && gain->keys.size()>=2);
    w.edit([&]{for(auto& clip:w.song.automation)if(clip.id==id){
        clip.keys.front().value=70;clip.keys.back().value=34;
    }});
    CHECK(w.song.cycle.end==start(131) && tr.clips==chords && tr.placements[0]==savedA);
    CHECK(navigate(w,129));
    CHECK(w.grab().save(dir+"/Long-arrangement.png"));
    const int anchor=start(131),pixel=a->xAt(anchor);
    wheel(w,anchor,120,Qt::ControlModifier);
    CHECK(a->page.length==ClipTicks && std::abs(a->xAt(anchor)-pixel)<4);
    const int viewed=a->page.first;
    wheel(w,anchor,-120,Qt::ShiftModifier);
    CHECK(a->page.first>viewed && w.tick()==start(129));
    key(w,Qt::Key_0,Qt::ControlModifier);
    CHECK(a->page.first==0 && a->page.end()==136*measure);
    CHECK(w.grab().save(dir+"/Song-overview.png"));
    const auto original=std::make_unique<Song>(w.song);
    const auto path=dir+"/Long.ayaori";CHECK(w.saveAs(path));
    w.newProject();CHECK(w.song.trackCount()==0 && a->page.first==0 && a->page.length==SongTicks);
    w.openFile(path);refocus(w);
    CHECK(w.song==*original && w.song.endTick()==136*measure && w.sound.looping());
    CHECK(navigate(w,129));
    CHECK(bounce(w,tmp.filePath("loop.wav"),false,3));
    CHECK(!compareLoop(w.song,tmp.filePath("loop.wav"),Rate));
    CHECK(!compareLoop(w.song,tmp.filePath("loop44.wav"),44100));
    CHECK(bounce(w,tmp.filePath("bars.wav"),false,2,129,130,dir+"/Range.png"));
    QFile loop(tmp.filePath("loop.wav")),bars(tmp.filePath("bars.wav"));
    CHECK(loop.open(QFile::ReadOnly) && bars.open(QFile::ReadOnly) && loop.readAll()==bars.readAll());
    CHECK(bounce(w,tmp.filePath("section.mid"),true,2,129,130));
    CHECK(bounce(w,tmp.filePath("long.mid"),true,0));
    CHECK(QFileInfo(tmp.filePath("long.mid")).size()>QFileInfo(tmp.filePath("section.mid")).size());
    CHECK(bounce(w,tmp.filePath("long.wav"),false,0));
    QFile file(tmp.filePath("long.wav"));
    CHECK(file.open(QFile::ReadOnly) && file.size()==44LL+136*2*Rate*4);
    auto header=file.read(44);
    CHECK(header.left(4)=="RIFF" && qFromLittleEndian<quint32>(header.constData()+40)==136*2*Rate*4);
    CHECK(file.seek(44LL+128*2*Rate*4));loop.seek(44);
    CHECK(file.read(4*Rate*4)==loop.read(4*Rate*4));
    w.resize(820,520);pump();
    CHECK(navigate(w,513) && w.song==*original);
    CHECK(w.grab().save(dir+"/Compact-future.png"));
    w.seek(start(2048));pump();CHECK(w.tick()==start(2048) && w.song.endTick()==136*measure);
    CHECK(w.time->text().startsWith("2048.") && w.time->width()>=w.time->sizeHint().width());
    CHECK(w.grab().save(dir+"/Limit-2048.png"));
    w.newProject();
    auto minimum=[&](int bars){
        bool ok=false;
        QTimer::singleShot(0,&w,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog)return;
            auto* value=dialog->findChild<QSpinBox*>("minimumBars");
            if(value){
                value->setValue(bars);ok=value->value()==bars;
                dialog->accept();
            }else dialog->reject();
        });
        w.signature(0);refocus(w);return ok;
    };
    CHECK(minimum(2048) && w.song.minimumTicks==MaxSongTicks && w.song.endTick()==MaxSongTicks);
    key(w,Qt::Key_0,Qt::ControlModifier);CHECK(a->page.length==MaxSongTicks);
    int marks=0;
    eachGridMark(w.song.meter,0,MaxSongTicks,a->span(),[&](int tick,const Signature&,int){
        if(tick%measure)marks+=100000;
        ++marks;
    });
    CHECK(marks>0 && marks<=1+a->span()/7);
    CHECK(minimum(0) && !w.song.minimumTicks);
    w.edit([&]{w.song.meter.set({start(129),3,4});});
    CHECK(inputBar(w,137,[&]{key(w,Qt::Key_G,Qt::ControlModifier);}));
    CHECK(w.tick()==start(129)+24*PPQ && w.song.meter.position(w.tick()).bar==137);
    CHECK(w.song.endTick()==SongTicks);
    w.newProject();
    CHECK(workflow::legacySource(w,"lead") && navigate(w,129) && openAt(start(129)+PPQ));
    note(0,60);CHECK(w.clip().notes.size()==1);
    // Duplicate a remote clip adjacent to itself, never at the old 5th bar.
    key(w,Qt::Key_D,Qt::ControlModifier|Qt::ShiftModifier);
    CHECK(w.slot==1 && tr.start(1)==start(133) && tr.end(1)==start(137));
    auto twice=std::make_unique<Song>(w.song);key(w,Qt::Key_D,Qt::ControlModifier|Qt::ShiftModifier);
    CHECK(w.song==*twice && !w.duplicateAction->isEnabled());
    w.undo();CHECK(tr.clips[1].notes.empty() && tr.clips[0].notes.size()==1);
    // A project containing only late material should open on that material.
    auto late=std::make_unique<Song>(w.song);w.load(*late);refocus(w);
    CHECK(a->page.first<=start(129) && a->page.end()>start(129) && w.tick()==0);
    CHECK(adjust(w,at(start(129)+PPQ),"movePattern",6));
    CHECK(navigate(w,1) && openAt(start(5)+PPQ) && w.slot==1);
    note(0,67);CHECK(w.clip().notes.size()==1 && tr.end(1)<=tr.start(0));
    CHECK(w.song.valid() && tr.clips[0]==late->tracks[0].clips[0]);
    w.newProject();
    std::puts("New -> Repeat 32 -> Go 129 -> B -> Move 193 + cancel + trim -> automation 136 -> loop -> reopen -> range and song WAV + MIDI");
    return 0;
}
}
