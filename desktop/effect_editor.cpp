// SPDX-License-Identifier: GPL-3.0-only
#include "effect_editor.hpp"
#include "capture_bar.hpp"
#include "window.hpp"
#include "channels.hpp"
#include "control_lane.hpp"
#include "src/devices/ui/controls.hpp"
#include "src/devices/ui/device_rack.hpp"
#include <QHideEvent>
#include <QScreen>
#include <QShortcut>
#include <QShowEvent>
#include <QVBoxLayout>
#include <algorithm>

namespace ui {
namespace {
constexpr QSize EqEditorSize{680,476};
constexpr QSize RackEditorSize{550,446};
// Leave the list of slots reachable on the first click. If there is
// room, a second window can fit under that list instead of covering the
// first. Never move an editor the user has already placed.
void placeNewEditor(Window& w,QDialog& editor){
    auto* slotsView=w.mixer->findChild<QWidget*>("insertList");
    if(!slotsView || !slotsView->isVisible())return;
    const auto room=w.screen()->availableGeometry().adjusted(12,40,-12,-12);
    const auto area=QRect(w.mapToGlobal(QPoint()),w.size()).intersected(room);
    const auto chain=QRect(slotsView->mapToGlobal(QPoint()),slotsView->size());
    if(area.width()<editor.width() || area.height()<editor.height())return;
    const int right=area.right()-editor.width()+1,bottom=area.bottom()-editor.height()+1;
    int left=std::max(area.left(),(area.left()+chain.left()-editor.width())/2);
    // Centring the first window solely against the slots can strand
    // enough space on the left to make its neighbour overlap on the
    // right. Reserve a column *before* showing the first window.
    if(w.effectEditors.isEmpty()){
        constexpr int gap=32; // room for the native window frames
        for(const auto size:{EqEditorSize,RackEditorSize}){
            const int limit=right-size.width()-gap;
            if(limit<area.left() || area.bottom()-chain.bottom()<size.height()+gap)continue;
            left=std::min(left,limit);
            break;
        }
    }
    const int top=std::clamp(area.center().y()-editor.height()/2-65,area.top(),bottom);
    const int under=std::clamp(std::max(top+115,chain.bottom()+56),area.top(),bottom);
    auto clear=[&](QPoint pos){
        QRect frame(pos,editor.size());
        if(!area.contains(frame) || frame.intersects(chain))return false;
        for(auto* other:std::as_const(w.effectEditors)){
            if(other->isVisible() && !other->isMinimized() &&
               other->frameGeometry().adjusted(-10,-32,10,10).intersects(frame))return false;
        }
        editor.move(pos);return true;
    };
    if(clear({left,top}) || clear({std::min(right,chain.left()+24),under}))return;
    const int stagger=26*int(w.effectEditors.size()%6);
    editor.move(std::clamp(left+stagger,area.left(),right),
                std::min(bottom,(editor.width()>chain.left()-area.left()?under:top)+stagger));
}

// Keep one stable copy for the controls' references. Commit only the
// processor parameters. Reordering or mixing from another window never
// transplants an old project/chain, even during a drag.
class BuiltinEditor final : public EffectEditor {
    History draft;
    devices::Parameters base;
    devices::DeviceRack* panel;
    devices::Slot& value() { return draft.song.rack.bus[bus].entries[0]; }

    void bindParameters(){
        using namespace ayaori::devices;
        const auto& slot=value();
        auto attach=[&](const NativeField& entry,int band=-1){
            auto name=QString::fromUtf8(entry.widget.data(),qsizetype(entry.widget.size()));
            if(band>=0)name+=QString::number(band+1);
            auto* control=panel->findChild<QWidget*>(name);
            if(!control)return;
            const auto key=insertKey(bus,slot,entry.field);
            if(auto* dial=dynamic_cast<ayaori::devices::ui::Dial*>(control)){
                dial->parameterMenu=[this,key](QPoint at,std::function<void()> type){
                    if(auto info=w.song.control(key);info && live())
                        w.showAutomationMenu(at,controlTarget(key,info->steps>0),std::move(type));
                };
                dial->setToolTip(dial->toolTip()+"\nRight-click: automation or type. Shift+right-click: type.");
            }else w.controlMenu(control,key);
        };
        for(auto& field:InsertFields)if(field.type==slot.type())attach(field);
        if(slot.type()==Fx::Eq){
            for(int i=0;i<7;++i)for(int j=0;j<3;++j)attach(EQFields[i][j],i);
            // The one filter selector belongs to the currently visible
            // band. Resolve it at request time, not when opening the EQ.
            auto* selector=panel->findChild<QWidget*>("filterType");
            selector->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(selector,&QWidget::customContextMenuRequested,this,[this,selector](QPoint pos){
                if(!live())return;
                for(int i=0;i<7;++i){
                    auto* knob=panel->findChild<QWidget*>("eqHz"+QString::number(i+1));
                    if(knob && knob->isVisible()){
                        const auto key=insertKey(bus,value(),EQFields[i][3].field);
                        w.showAutomationMenu(selector->mapToGlobal(pos),controlTarget(key,true));
                        break;
                    }
                }
            });
        }
        if(auto* power=panel->findChild<QWidget*>("devicePower"))
            w.controlMenu(power,insertKey(bus,slot,Native::Bypass));
    }
    void commitDraft(){
        auto* current=live();
        if(current && current->settings==base && value().settings!=base){
            auto proposed=value().settings;
            value().settings=base;
            if(!captureDraft(proposed))w.edit([&]{current->settings=proposed;});
            else refresh();
        }else refresh();
    }
    void audition(){
        const auto* current=live();
        if(!current || current->settings!=base || !w.sound.playing())return;
        auto shadow=w.song;
        shadow.rack.bus[bus].find(id)->settings=value().settings;
        if(shadow.valid())w.sound.publish(w.compileLive(shadow));
    }
    void syncPanel() override {
        const auto* current=live();
        if(!current)return;
        if(base!=current->settings){
            panel->cancelGesture();
            base=value().settings=current->settings;
        }
        // The delay plot follows real tempo automation. The local model
        // contains no clips, no other inserts and no second Undo history.
        draft.song.bpm=w.song.value(Tempo,w.tick());
        panel->setPlayhead(w.tick());
        panel->refresh();
    }
    bool editing() const override {return panel->editing();}
public:
    BuiltinEditor(Window& owner,int target,int slot)
      :EffectEditor(owner,target,slot),panel(new devices::DeviceRack(this)){
        setObjectName("effectDialog");
        auto box=new QVBoxLayout(this);
        box->setContentsMargins(0,0,0,0);
        box->setSpacing(0);
        addCapture(box);
        box->addWidget(panel,1);
        if(bus<devices::Master)draft.song.activate(bus);
        if(bus>devices::Master)draft.song.rack.routing.groups[bus-devices::FirstBus].name="Bus";
        value()=*live();
        base=value().settings;
        auto& fx=draft.song.rack.bus[bus];
        fx.count=1;
        fx.nextId=id+1;
        panel->bindPanel(draft,bus,id,[this]{commitDraft();});
        panel->setSampleRate(Rate);
        panel->setPreview([this]{audition();});
        bindParameters();
        // A reset is not a knob gesture, even if it happens to change
        // just one parameter. Do not bind a lane to that parameter.
        if(auto* reset=panel->findChild<QAbstractButton*>("deviceReset")){
            connect(reset,&QAbstractButton::pressed,this,[this]{setProperty("resetInProgress",true);});
            connect(reset,&QAbstractButton::released,this,[this]{
                QTimer::singleShot(0,this,[this]{setProperty("resetInProgress",false);});
            });
        }
        const QSize desired=value().type()==devices::Fx::Eq ? EqEditorSize : RackEditorSize;
        resize(desired.boundedTo(owner.screen()->availableSize()-QSize(40,70)));
    }
    bool cancel() override {return panel->cancelGesture();}
    void meter(const devices::Meters& levels) override {
        draft.song.bpm=w.song.value(Tempo,w.tick());
        panel->setPlayhead(w.tick());
        // The UI can repaint twice between two audio callbacks. An
        // empty queue is not a measurement of silence.
        if(!w.sound.playing())panel->setMeters({});
        else if(levels.bus[bus].find(id))panel->setMeters(levels);
    }
};
}

EffectEditor::EffectEditor(Window& owner,int target,int slot)
    :QDialog(&owner),kind(owner.song.rack.bus[target].find(slot)->type()),w(owner),bus(target),id(slot){
    setProperty("fxBus",bus);
    setProperty("fxSlotId",id);
    setWindowFlag(Qt::WindowMinMaxButtonsHint);
    setWindowFlag(Qt::WindowContextHelpButtonHint,false);
    auto shortcut=[this](QKeySequence key,auto action){
        auto* command=new QShortcut(key,this);
        command->setAutoRepeat(false);
        connect(command,&QShortcut::activated,this,action);
    };
    shortcut(QKeySequence(Qt::Key_Space),[this]{w.togglePlay();});
    shortcut(QKeySequence::Undo,[this]{w.undo(false);});
    shortcut(QKeySequence("Ctrl+Y"),[this]{w.undo(true);});
    shortcut(QKeySequence("Ctrl+Shift+Z"),[this]{w.undo(true);});
    shortcut(QKeySequence::Save,[this]{if(!editing())w.save();});
    connect(this,&QDialog::finished,this,[this]{retire();});
}
devices::Slot* EffectEditor::live() const {
    if(retired || !channelVisible(w.song,bus))return nullptr;
    auto* effect=w.song.rack.bus[bus].find(id);
    return effect && effect->type()==kind ? effect : nullptr;
}
void EffectEditor::addCapture(QVBoxLayout* box){
    using namespace ayaori::devices;
    capture=new CaptureBar(this,w.prefs.touch);
    auto* label=new QLabel(capture);
    label->setTextFormat(Qt::PlainText);
    label->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    label->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    label->setMinimumWidth(80);
    label->setFont(type(12,true));
    static_cast<QHBoxLayout*>(capture->layout())->addWidget(label,2);
    connect(this,&QWidget::windowTitleChanged,label,[label](const QString& name){
        label->setText(name);label->setToolTip(name);
    });
    box->addWidget(capture);
    auto item=[&](Native field){
        const auto key=insertKey(bus,*live(),field);
        if(auto info=w.song.control(key)){
            capture->add(key.parameter,QString::fromStdString(info->name),[this,key]{
                if(auto info=w.song.control(key);info && live())
                    w.placeAutomation(controlTarget(key,info->steps>0));
            });
        }
    };
    item(Native::Mix);item(Native::Bypass);
    for(const auto& entry:InsertFields)if(entry.type==kind)item(entry.field);
    if(kind==Fx::Eq)for(const auto& band:EQFields)for(const auto& entry:band)item(entry.field);
    capture->seal();
}
std::function<void()> EffectEditor::captureSlot(bool bypass,int amount){
    using namespace ayaori::devices;
    auto* effect=live();
    if(!capture || !capture->armed() || !effect)return {};
    const auto key=insertKey(bus,*effect,bypass?Native::Bypass:Native::Mix);
    auto info=w.song.control(key);
    if(!info){capture->unsupported();return {};}
    info->initial=amount;
    capture->cancel();
    return [this,key,info=*info]{if(live())w.captureParameter(key,info);};
}
bool EffectEditor::captureDraft(const devices::Parameters& proposal){
    using namespace ayaori::devices;
    const auto* current=live();
    if(!capture || !capture->armed() || !current || property("resetInProgress").toBool())return false;
    auto difference=current->settings;
    const NativeField* change=nullptr;
    auto check=[&](const NativeField& field){
        if(field.type==kind && !change && field.read(proposal)!=field.read(difference)){
            field.write(difference,field.read(proposal));
            change=&field;
        }
    };
    for(const auto& field:InsertFields)check(field);
    if(kind==Fx::Eq)for(const auto& band:EQFields)for(const auto& field:band)check(field);
    if(!change){
        auto power=*current;
        power.power(!power.enabled());
        if(power.settings==proposal)if(auto accept=captureSlot(true,int(!power.enabled()))){
            accept();return true;
        }
    }
    // A linked gesture (e.g. dragging two EQ axes) is not one control.
    // Leave it as a normal edit and point to the exact parameter list.
    if(!change || difference!=proposal){capture->unsupported();return false;}
    const auto key=insertKey(bus,*current,change->field);
    auto info=w.song.control(key);
    if(!info){capture->unsupported();return false;}
    info->initial=double(change->read(proposal))/change->divisor;
    capture->cancel();
    w.captureParameter(key,*info);
    return true;
}
void EffectEditor::armAutomation(){if(live() && capture)capture->armNext();}
void EffectEditor::refresh(){
    if(!live())return;
    const auto name=devices::describeFx(kind)->name;
    auto title=QString::fromUtf8(name.data(),qsizetype(name.size()))+" · "+channelName(w.song,bus)+" · #"+QString::number(id);
    if(!live()->enabled())title+=" · Bypass";
    if(title!=windowTitle())setWindowTitle(title);
    syncPanel();
}
void EffectEditor::showEvent(QShowEvent* event){
    QDialog::showEvent(event);
    w.sound.editorMetersWanted.store(true,std::memory_order_relaxed);
    refresh();
}
void EffectEditor::hideEvent(QHideEvent* event){
    cancel();
    const auto needed=std::any_of(w.effectEditors.cbegin(),w.effectEditors.cend(),
        [this](const EffectEditor* other){return other!=this && other->isVisible();});
    w.sound.editorMetersWanted.store(needed,std::memory_order_relaxed);
    QDialog::hideEvent(event);
}
void EffectEditor::reject(){
    if(!cancel())QDialog::reject();
}
void EffectEditor::retire(){
    if(retired)return;
    retired=true;
    w.effectEditors.removeOne(this);
    hide();
    // Undo or deleting an insert can originate in this editor.
    deleteLater();
}

void Window::editEffect(int target,int id,bool armAutomation){
    if(!channelVisible(song,target))return;
    const auto* slot=song.rack.bus[target].find(id);
    if(!slot)return;
    EffectEditor* editor=nullptr;
    for(auto* candidate:std::as_const(effectEditors)){
        if(candidate->matches(target,id) && candidate->present()){editor=candidate;break;}
    }
    if(!editor){
        editor=slot->type()==devices::Fx::Neptunia
            ? makeVoiceEditor(*this,target,id) : new BuiltinEditor(*this,target,id);
        placeNewEditor(*this,*editor);
        effectEditors.push_back(editor);
    }
    editor->refresh();
    if(editor->isMinimized())editor->showNormal();
    else editor->show();
    editor->raise();
    editor->activateWindow();
    if(armAutomation)editor->armAutomation();
}
void Window::syncEffects(bool close){
    // Retiring a window removes its entry synchronously. Keep this snapshot
    // valid until all handlers have unwound and deferred deletion can run.
    const auto open=effectEditors;
    for(auto* editor:open){
        if(close || !editor->present())editor->retire();
        else editor->refresh();
    }
}
bool Window::cancelEffectGesture(){
    for(auto* editor:std::as_const(effectEditors))if(editor->cancel())return true;
    return false;
}
void Window::feedEffects(const devices::Meters& levels){
    for(auto* editor:std::as_const(effectEditors))
        if(editor->isVisible() && editor->present())editor->meter(levels);
}
} // namespace ui
