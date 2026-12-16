// SPDX-License-Identifier: GPL-3.0-only
#include "audio_clip_view.hpp"
#include "../project_assets.hpp"
#include "window.hpp"
#include "browser.hpp"
#include "channels.hpp"
#include "library.hpp"
#include <QFileDialog>
#include <QFileInfo>
#include <cmath>

namespace ui {
void importAudio(Window& w,int tick,QString path,int target){
    if(target>=int(w.song.tracks.size()) || (target>=0 && w.song.tracks[target].active &&
        !w.song.tracks[target].isAudio()))return;
    if(target<0 && w.freeTrack()<0){w.status->setText("All tracks are in use. Remove a track before adding audio.");return;}
    if(path.isEmpty())path=QFileDialog::getOpenFileName(&w,"Add audio clip",w.browser->current,
        "Wave audio (*.wav *.WAV)",nullptr,w.testing?QFileDialog::DontUseNativeDialog:QFileDialog::Options{});
    const int track=target>=0?target:w.freeTrack();
    if(path.isEmpty() || track<0)return;
    const auto name=QFileInfo(path).completeBaseName();
    // The browser decodes asynchronously. Absolute paths are kept in the
    // local profile, not in the portable project document.
    const int first=std::clamp(tick/Step*Step,0,MaxSongTicks-Step);
    w.install({"audio",name,"Sample",{},path,Role::Sample,Device::Wave,{}},track,0,false,false,first);
}
bool placeAudio(Window& w,int track,SamplePtr source,const QString& name,int tick){
    if(!source || track<0 || track>=int(w.song.tracks.size()))return false;
    auto& channel=w.song.tracks[track];
    if(channel.active && !channel.isAudio())return false;
    if(channel.emptyAudio && tick<0)tick=0;
    const bool append=channel.sample.region && tick>=0;
    if(!channel.active && tick<0)return false;
    auto placement=tick<0?*channel.sample.region:AudioRegion{tick};
    if(channel.active)placement.label=trackLabel(name.section('/',-1).section('\\',-1)).toUtf8().toStdString();
    // Before the first Save the author can still choose linked media.
    // Equal PCM at two paths must therefore remain independently relinkable;
    // repeated drops of one file still use a single immutable buffer.
    const auto browserSource=w.browser->sample==source?source:SamplePtr{};
    auto same=[&](const SamplePtr& other){
        if(!other || other->source.missing!=source->source.missing)return false;
        if(!source->source.sha256.empty() || !other->source.sha256.empty())
            return assets::sameSource(source,other);
        return other==source || *other==*source; // embedded legacy audio
    };
    for(const auto& row:w.song.tracks){
        if(!row.active)continue;
        if(same(row.sample.data)){source=row.sample.data;break;}
        auto found=std::find_if(row.extraAudio.begin(),row.extraAudio.end(),
            [&](const SampleSlot& item){return same(item.data);});
        if(found!=row.extraAudio.end()){source=found->data;break;}
    }
    SampleSlot sample{source,60,0,0,placement};
    for(const auto& saved:w.song.retainedAudio)if(assets::sameSource(saved.data,source)){
        sample=saved;
        sample.data=source;
        sample.region->tick=placement.tick;
        if(tick<0)sample.region=placement;
        break;
    }
    if(!audioSpan(sample,timelineRange(w.song,Rate,MaxSongTicks)).valid()){
        w.error("Not enough space before the project limit. Move the clip earlier or shorten it.");return false;
    }
    const auto before=std::make_unique<Song>(w.song);
    const int old=w.track,slot=w.slot;
    w.activateTrack(track,name);
    channel.emptyAudio=false;
    assets::forgetRetained(w.song,source);
    if(append)channel.extraAudio.push_back(std::move(sample));
    else channel.sample=std::move(sample);
    if(w.song!=*before && !w.commit(*before)){w.select(old,slot);return false;}
    // Reuse only the canonical buffer for this source in Files preview.
    if(browserSource && w.browser->sample==browserSource)w.browser->sample=std::move(source);
    w.sound.stopPreview();
    w.select(track,0);
    if(w.mode!=View::Arrange)w.changeView(View::Arrange);
    w.arrange->reveal(track);w.arrange->ensureTime(placement.tick);
    return true;
}
namespace {
struct Extremes {
    int lo=0,hi=0;
    void add(int v){lo=std::min(lo,v);hi=std::max(hi,v);}
    void add(Extremes b){lo=std::min(lo,b.lo);hi=std::max(hi,b.hi);}
};
// Summarize the immutable source once, not every time the cursor advances.
// Fine zoom inspects the actual samples at both cut boundaries. The cache
// holds weak keys so clearing history cannot keep recordings alive.
struct Peaks {
    static constexpr int block=64;
    std::weak_ptr<const Sample> source;
    std::vector<std::array<Extremes,2>> fine,coarse;
    void build(const SamplePtr& s){
        source=s;
        fine.assign((s->frames()+block-1)/block,{});
        coarse.assign((fine.size()+block-1)/block,{});
        for(int i=0;i<s->frames();++i)for(int ch=0;ch<s->channels;++ch)
            fine[i/block][ch].add(s->pcm[i*s->channels+ch]);
        for(size_t i=0;i<fine.size();++i)for(int ch=0;ch<s->channels;++ch)
            coarse[i/block][ch].add(fine[i][ch]);
    }
    Extremes range(const Sample& s,int ch,int first,int end) const{
        Extremes result;
        while(first<end){
            if(first%(block*block)==0 && first+block*block<=end){
                result.add(coarse[first/(block*block)][ch]);first+=block*block;
            }else if(first%block==0 && first+block<=end){
                result.add(fine[first/block][ch]);first+=block;
            }else result.add(s.pcm[first++*s.channels+ch]);
        }
        return result;
    }
};
const Peaks& peaks(const SamplePtr& source){
    // A single visible lane can contain many more sources than tracks.
    // Avoid evicting its first waveform while painting its last one.
    static thread_local std::vector<Peaks> entries;
    for(const auto& item:entries)if(item.source.lock()==source)return item;
    std::erase_if(entries,[](const Peaks& p){return p.source.expired();});
    if(entries.size()>=MaxAudioClips+2)entries.erase(entries.begin());
    auto& item=entries.emplace_back();item.build(source);return item;
}
}
void drawWaveform(QPainter& painter,QRect area,const SampleSlot& slot,QColor ink,bool stereo,
                  const std::function<double(int)>& position,const std::function<float(int)>& gain){
    if(!slot.data || area.isEmpty())return;
    const auto visible=painter.hasClipping()?area.intersected(painter.clipBoundingRect().toAlignedRect()):area;
    if(visible.isEmpty())return;
    const auto& cache=peaks(slot.data);
    const auto& data=*slot.data;
    const int lanes=stereo?data.channels:1;
    const auto frame=[&](int x){
        const auto u=position?position(x):double(x-area.x())/area.width();
        return slot.first+std::clamp(int(u*slot.frames()),0,slot.frames());
    };
    painter.save();painter.setRenderHint(QPainter::Antialiasing,false);painter.setPen(ink);
    int left=frame(visible.left());
    for(int x=visible.left();x<=visible.right();++x){
        const auto right=frame(x+1);
        const int from=std::min(left,slot.end()-1),to=std::max(from+1,right);
        const float amplitude=gain?gain(x):1.f;
        for(int lane=0;lane<lanes;++lane){
            auto e=cache.range(data,lane,from,to);
            if(lanes==1 && data.channels==2)e.add(cache.range(data,1,from,to));
            const int height=area.height()/lanes;
            const int middle=area.y()+lane*height+height/2;
            const auto y=[&](int value){return middle-int(std::lround((height-2)*value*amplitude/65536.));};
            painter.drawLine(x,y(e.hi),x,y(e.lo));
        }
        left=right;
    }
    painter.restore();
}
}
