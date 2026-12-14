// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "channels.hpp"
#include <QStringList>
#include "src/devices/native_fields.hpp"

namespace ui {
// A lane can be moved to another row. Its caption always identifies the
// actual owner and insert, not the row containing this particular clip.
inline QString boundCaption(const ayaori::Song& song,ayaori::Target target,int lane=-1){
    using namespace ayaori;
    const auto& key=target.key;
    const auto* clip=song.find(target);
    if(!clip)return QStringLiteral("Unavailable");
    const auto& info=clip->info;
    QStringList parts;
    if(key.orphan){
        parts<<"Missing"<<QString::fromStdString(info.source);
    }else if(key.kind!=OwnerKind::Track || key.bus()!=lane){
        parts<<channelName(song,key.bus());
    }
    if(key.device==DeviceKind::Insert){
        if(auto* fx=devices::describeFx(devices::Fx(key.type)))
            parts<<QString::fromUtf8(fx->name.data(),qsizetype(fx->name.size()))+" #"+QString::number(key.instance);
    }else if(key.device==DeviceKind::SoundFont)parts<<"SoundFont";
    else if(key.device==DeviceKind::VstInsert)parts<<"VST3 FX";
    parts<<QString::fromStdString(info.name);
    return parts.join(" · ");
}
inline QString boundValue(const ayaori::ControlInfo& info,int code){
    if(info.steps==1 && info.minimum==0 && info.maximum==1)return code?"On":"Off";
    auto value=QString::number(info.native(code),'g',7);
    if(!info.unit.empty())value+=" "+QString::fromStdString(info.unit);
    return value;
}
}
