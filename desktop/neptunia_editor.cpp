// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include "ay_host.hpp"
#include <QLabel>
#include "control_lane.hpp"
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
    QLabel* missing{};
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
            if(!captureDraft(draft))w.edit([&]{*p=draft;});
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
        box->setSpacing(0);
        addCapture(box);
        box->addWidget(panel,1);
        missing=new QLabel("External Neptunia unavailable. Reinstall and replace this slot to relink.",this);
        missing->setWordWrap(true);
        missing->hide();
        box->addWidget(missing);
        panel->setObjectName("neptuniaEditor");
        panel->setAccessibleName("Neptunia pitch and formant");
        using devices::Native;
        const auto bind=[&](QString name,Native field){
            const auto key=devices::insertKey(bus,*live(),field);
            for(const auto& tag:{name,name+"Value"})
                if(auto* control=panel->findChild<QWidget*>("neptunia"+tag))w.controlMenu(control,key);
        };
        bind("Pitch",Native::Transpose);bind("Formant",Native::Formant);
        bind("Correction",Native::Correction);bind("Speed",Native::Speed);
        bind("Glide",Native::Glide);bind("Chromatic",Native::Auto);
        bind("Tonic",Native::Tonic);bind("Scale",Native::Scale);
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
            draft.binarySha=slot->binarySha;
            if(dragging){
                if(!preview.isActive() && w.sound.playing())preview.start();
            }else if(draft!=*slot){
                if(!captureDraft(draft))w.edit([&]{*slot=draft;});
                else refresh();
            }
        };
        panel->onEndEdit=[this]{finish(true);};
        panel->onCancelEdit=[this]{finish(false);};
        const QSize header(0,box->itemAt(0)->widget()->height());
        const auto room=w.screen()->availableSize()-QSize(40,70)-header;
        const QSize panelSize(1000,570);
        resize(panelSize.scaled(panelSize.boundedTo(room),Qt::KeepAspectRatio).expandedTo(QSize(720,410))+header);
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
        missing->setVisible(p->enabled && !p->binarySha.empty() && !w.ay->effectReady(p->binarySha));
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
