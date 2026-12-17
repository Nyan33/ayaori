// SPDX-License-Identifier: GPL-3.0-only
#include "ay_host.hpp"
#include "window.hpp"
#include "library.hpp"
#include "channels.hpp"
#include "../src/devices/ay_effect.hpp"
#include <QMessageBox>
#include <QCheckBox>
#include <QDir>

namespace ui::native {
namespace {
constexpr auto identity="org.ayaori.neptunia";
QString grantKey(const QString& pin){return QString(identity)+":"+pin;}
constexpr float factor=100.f;
std::vector<uint8_t> state(const sdk::Module& module,const devices::Neptunia& p,int rate){
    if(module.metadata().id!=identity || module.metadata().version!="1.0.0" ||
       module.api().role!=AY_EFFECT_V2 || module.api().flags!=AY_MIDI_V2 ||
       module.api().parameter_count!=8)throw std::runtime_error("Neptunia 1.0 effect profile required.");
    sdk::Instance control(module,rate);
    const float settings[]{p.transposeCents/factor,p.formantCents/factor,p.correction/factor,
        float(p.speedMs),float(p.glideMs),float(p.chromatic),float(p.tonic),float(p.scale)};
    for(unsigned n=0;n<8;++n)if(!control.set(8201+n,settings[n]))
        throw std::runtime_error("The approved Neptunia rejected its parameters.");
    return control.save();
}
}
void Host::attachEffect(const Entry& e,int bus,int anchor,bool replace,int position) try {
    if(e.device!=Device::Ayplug || e.role!=Role::Effect || !e.available() || e.ayId!=identity || bus<0 || bus>=devices::BusCount || !channelVisible(w.song,bus) ||
       (bus<devices::Master && w.song.rack.instruments[bus].midiPort))
        throw std::runtime_error("Select a receiving channel and a supported external effect.");
    auto pkg=inspect(e.location,e.ayId,e.ayPin);
    const auto old=grants.value(grantKey(pkg.pin));
    auto previous=std::make_unique<Song>(w.song);
    // A project reload clears the live module, not the user's saved grant.
    // Still compare the full install, not just the DSP hash.
    if(old.pkg==pkg && pkg.editor.isEmpty()){
        if(old.code)old.code->checkInstallation();
        else{
            auto code=std::make_shared<Program>(pkg);
            state(*code->module,{},Rate);
            grants.insert(grantKey(pkg.pin),Grant{pkg,old.remember,code});
        }
    }else{
        QMessageBox consent(QMessageBox::Question,"External Neptunia",{},QMessageBox::Yes|QMessageBox::Cancel,&w);
        consent.setObjectName("ayEffectTrust");
        consent.setDefaultButton(QMessageBox::Cancel);
        consent.setTextFormat(Qt::PlainText);
        consent.setText("Allow this Neptunia processor to run inside Studio?");
        consent.setInformativeText(QDir::toNativeSeparators(pkg.path)+"\nVersion: "+pkg.version+"\nSHA-256: "+pkg.pin+
            (!old.pkg.id.isEmpty() && old.pkg.version.isEmpty()?
                "\nOlder approval without a version. Please review this installation once.":""));
        auto* rememberBox=new QCheckBox("Remember this exact installation", &consent);
        rememberBox->setEnabled(!w.settingsPath.isEmpty());
        consent.setCheckBox(rememberBox);
        if(consent.exec()!=QMessageBox::Yes || *previous!=w.song)return;
        // The released Neptunia has no native companion. Never silently
        // approve executable UI when authorizing this processor.
        pkg.editor.clear();pkg.editorPin.clear();pkg.asset.clear();pkg.assetPin.clear();
        auto code=std::make_shared<Program>(pkg);
        state(*code->module,{},Rate);
        grants.insert(grantKey(pkg.pin),Grant{pkg,rememberBox->isChecked(),code});
        if(rememberBox->isChecked())remember();
    }
    auto& rack=w.song.rack.bus[bus];
    if(anchor&&!rack.find(anchor))return;
    if(replace && anchor){
        if(auto* voice=std::get_if<devices::Neptunia>(&rack.find(anchor)->settings);
           voice && !voice->binarySha.empty() && voice->binarySha==pkg.pin.toStdString()){
            if(w.sound.playing())w.sound.publish(w.compileLive(w.song));
            w.editEffect(bus,anchor);return;
        }
    }
    const int id=replace?rack.replace(anchor,devices::Fx::Neptunia):
        position>=0?rack.insertAtRow(position,devices::Fx::Neptunia):
        rack.insert(anchor?rack.index(anchor):rack.count,devices::Fx::Neptunia);
    if(!id)throw std::runtime_error("Cannot insert another effect.");
    rack.get<devices::Neptunia>(id).binarySha=pkg.pin.toStdString();
    if(w.commit(*previous)){w.mixer->inspect(bus,id);w.editEffect(bus,id);}
} catch(const std::exception& failure){w.error(QString::fromUtf8(failure.what()));}

bool Host::effectReady(const std::string& pin) const {
    return bool(grants.value(grantKey(QString::fromStdString(pin))).code);
}
devices::ExternalEffectFactory Host::effects(const Song& song,bool strict) const {
    QMap<std::string,Code> builds;
    for(const auto& bus:song.rack.bus)for(int j=0;j<bus.count;++j){
        const auto* p=std::get_if<devices::Neptunia>(&bus.entries[j].settings);
        if(!p || !p->enabled || p->binarySha.empty() || builds.contains(p->binarySha))continue;
        Code code;
        auto found=grants.find(grantKey(QString::fromStdString(p->binarySha)));
        if(found!=grants.end()){
            if(!found->code && found->error.isEmpty()){
                // The exact locally authorized installation is the only
                // eligible executable; projects do not carry any path.
                try{
                    found->code=std::make_shared<Program>(found->pkg);
                }catch(const std::exception& failure){
                    found->error=QString::fromUtf8(failure.what());
                }
            }
            code=found->code;
        }
        builds.insert(p->binarySha,code);
    }
    if(builds.empty())return {};
    return [builds=std::move(builds),strict](int,const devices::Slot& item,int rate)
        -> std::unique_ptr<devices::ExternalEffect>{
        const auto& p=std::get<devices::Neptunia>(item.settings);
        auto code=builds.value(p.binarySha);
        if(!code){
            if(strict)throw std::runtime_error("Missing external Neptunia. Relink the original effect before export.");
            return {};
        }
        return std::make_unique<devices::AyEffect>(code,*code->module,rate,state(*code->module,p,rate),devices::neptuniaLatency(rate));
    };
}
}
