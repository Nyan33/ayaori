// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include "drum_labels.hpp"
#include <QString>

namespace ui {
inline QString trackLabel(QString text){
    text=text.simplified();
    // Bound a display label without splitting the pair for its last code point.
    if(text.size()>48)text.truncate(text.at(47).isHighSurrogate()?47:48);
    text.remove(QChar(0x7f));
    for(auto& c:text)if(c.unicode()<32)c=QChar(' ');
    return text;
}
// A new sampler starts at middle C regardless of which slot happened
// to be free. Replacing an assigned sample keeps its original root.
inline int sampleRoot(const ayaori::Track& channel,int index){
    if(channel.sample.data)return channel.sample.rootKey;
    // External instruments do not inherit an implied drum/bass map
    // just because they occupied the first or second slot.
    if(!channel.active || (channel.generator<0 && (channel.external.binding || channel.ay.binding)))return 60;
    const auto source=channel.source(index);
    return source==0?36:source==1?41:60;
}
inline bool drumMap(const ayaori::Song& song,int index){
    const auto& channel=song.tracks[index];
    if(!channel.active || channel.isAudio())return false;
    if(channel.ay.binding)return hasForgeMap(channel.ay);
    return channel.source(index)==0 && !channel.external.binding && !channel.sample.data &&
        !song.rack.instruments[index].enabled && !song.rack.instruments[index].midiPort;
}
inline QString channelName(const ayaori::Song& song,int index) {
    if(index==ayaori::devices::Master)return QStringLiteral("Master");
    if(index>=ayaori::devices::FirstBus && index<ayaori::devices::BusCount)
        return QString::fromStdString(song.rack.routing.groups[index-ayaori::devices::FirstBus].name);
    if(index<0 || index>=int(song.tracks.size()))return {};
    const auto& track=song.tracks[index];
    if(!track.name.empty())return QString::fromStdString(track.name);
    if(!track.active)return QStringLiteral("Track %1").arg(index+1);
    switch(index){
    case 0:return QStringLiteral("Drums");
    case 1:return QStringLiteral("Bass");
    case 2:return QStringLiteral("Lead");
    default:return QStringLiteral("Track %1").arg(index+1);
    }
}
inline bool channelVisible(const ayaori::Song& song,int index){
    if(index>=ayaori::devices::Master)return song.rack.routing.exists(index);
    if(index<0 || index>=int(song.tracks.size()))return false;
    return song.tracks[index].active;
}
}
