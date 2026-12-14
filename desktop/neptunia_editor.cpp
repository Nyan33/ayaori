// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "effect_editor.hpp"
#include "ui/editor.hpp"
#include "src/devices/neptunia_bridge.hpp"
#include <QInputDialog>
#include <QScreen>
#include <QVBoxLayout>

namespace ui {
void Window::midiOutPort(int target){
    if(target<0 || target>=devices::Master)return;
    const auto& instrument=song.rack.instruments[target];
    if(!instrument.midiPort)return;
    QInputDialog d(this);
    d.setObjectName("midiOutRoute");
    d.setWindowTitle("MIDI Out · "+trackTitle(target));
    d.setInputMode(QInputDialog::IntInput);
    d.setIntRange(1,devices::MaxMidiPort);
    d.setIntValue(instrument.midiPort);
    d.setLabelText("Port  ·  Match MIDI In on Neptunia");
    if(auto* field=d.findChild<QSpinBox*>()){
        field->setObjectName("selectMidiPort");
        field->setAccessibleName("MIDI Out port");
        field->setMinimumHeight(prefs.touch?44:32);
    }
    d.setMinimumWidth(316);
    if(d.exec()!=QDialog::Accepted || !instrument.midiPort || instrument.midiPort==d.intValue())return;
    edit([&]{song.rack.instruments[target].midiPort=d.intValue();});
}

// Nonmodal, so the piano roll and playback remain available. Bind to the
// stable insert identity, never to a row or a pointer into the old project.
class VoiceEditor final : public EffectEditor {
    ::neptunia::Editor* panel;
    QTimer preview;
    devices::Neptunia base{},draft{};
    bool dragging=false,heardDraft=false;
    devices::Neptunia* current() const {
        auto slot=live();
        return slot?std::get_if<devices::Neptunia>(&slot->settings):nullptr;
    }
    void audition(){
        if(!dragging || !current() || !w.sound.playing() || *current()!=base)return;
        auto shadow=w.song;
        shadow.rack.bus[bus].get<devices::Neptunia>(id)=draft;
        w.sound.publish(w.compileLive(shadow));
        heardDraft=true;
    }
    void finish(bool save){
        if(!dragging)return;
        dragging=false;
        preview.stop();
        auto* p=current();
        if(save && p && *p==base && draft!=base){
            w.edit([&]{*p=draft;});
        }else if(heardDraft && w.sound.playing()){
            w.sound.publish(w.compileLive(w.song));
        }
        heardDraft=false;
        refresh();
    }
    bool editing() const override {return dragging;}
    bool cancel() override {
        if(!dragging)return false;
        finish(false);return true;
    }
public:
    VoiceEditor(Window& owner,int target,int slot):EffectEditor(owner,target,slot),
        panel(new ::neptunia::Editor(this)) {
        setObjectName("neptuniaDialog");
        auto box=new QVBoxLayout(this);
        box->setContentsMargins(0,0,0,0);
        box->addWidget(panel);
        panel->setObjectName("neptuniaEditor");
        panel->setAccessibleName("Neptunia pitch and formant");
        preview.setSingleShot(true);
        preview.setInterval(32);
        connect(&preview,&QTimer::timeout,this,[this]{audition();});
        panel->onBeginEdit=[this]{
            if(auto* slot=current()){
                base=draft=*slot;
                dragging=true;
            }
        };
        panel->onEdited=[this](const ::neptunia::Parameters& parameters,int port){
            auto* slot=current();
            if(!slot)return;
            draft=devices::voiceState(parameters,port,slot->enabled);
            if(dragging){
                if(!preview.isActive() && w.sound.playing())preview.start();
            }else if(draft!=*slot){
                w.edit([&]{*slot=draft;});
            }
        };
        panel->onEndEdit=[this]{finish(true);};
        panel->onCancelEdit=[this]{finish(false);};
        const auto room=w.screen()->availableSize()-QSize(40,70);
        const QSize panelSize(1000,570);
        resize(panelSize.scaled(panelSize.boundedTo(room),Qt::KeepAspectRatio).expandedTo(QSize(720,410)));
    }
    void syncPanel() override {
        auto* p=current();
        if(!p)return;
        if(dragging && *p!=base){
            dragging=false;
            preview.stop();
            heardDraft=false;
        }
        if(!dragging){
            panel->setParameters(devices::voiceParameters(*p));
            panel->setPort(p->port);
        }
        if(!p->enabled || !w.sound.playing())clear();
    }
    void clear(){
        panel->setTarget(-1);
        panel->setTelemetry({});
    }
    void meter(const devices::Meters& sample) override {
        if(!isVisible())return;
        if(!w.sound.playing() || !current() || !current()->enabled){clear();return;}
        if(const auto* slot=sample.bus[bus].find(id)){
            panel->setTelemetry(slot->voice);
            panel->setTarget(slot->voice.midiNote);
        }
    }
};
EffectEditor* makeVoiceEditor(Window& owner,int target,int slot){
    return new VoiceEditor(owner,target,slot);
}
} // namespace ui
