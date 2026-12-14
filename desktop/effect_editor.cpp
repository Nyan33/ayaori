// SPDX-License-Identifier: GPL-3.0-only
#include "effect_editor.hpp"
#include "window.hpp"
#include "channels.hpp"
#include "src/devices/ui/device_rack.hpp"
#include <QHideEvent>
#include <QScreen>
#include <QShortcut>
#include <QShowEvent>
#include <QVBoxLayout>
#include <algorithm>

namespace ui {
namespace {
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
    const int left=std::max(area.left(),(area.left()+chain.left()-editor.width())/2);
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

    void commitDraft(){
        auto* current=live();
        if(current && current->settings==base && value().settings!=base){
            w.edit([&]{current->settings=value().settings;});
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
        box->addWidget(panel);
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
        const QSize desired=value().type()==devices::Fx::Eq ? QSize(680,438) : QSize(550,408);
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

void Window::editEffect(int target,int id){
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
