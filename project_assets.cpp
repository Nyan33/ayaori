// SPDX-License-Identifier: GPL-3.0-only
#include "project_assets.hpp"
#include <map>

namespace ayaori::assets {
namespace {
constexpr int IdLimit=1000000000;
void clearSlot(Track& row,int slot) {
    auto& clip=row.clips[slot];
    clip.notes.clear();clip.pattern=0;
    row.placements[slot]={};
}
bool copyNotes(Song& song,Clip& dest,const Clip& src){
    if(song.nextId>IdLimit-int(src.notes.size()))return false;
    dest.notes=src.notes;
    for(auto& note:dest.notes)note.id=song.nextId++;
    return true;
}
void removeRegion(Track& row,int index) {
    if(row.extraAudio.empty()){
        row.sample={};
        row.emptyAudio=true;
        return;
    }
    if(!index)row.sample=row.extraAudio.front();
    row.extraAudio.erase(row.extraAudio.begin()+std::max(0,index-1));
}
}
bool needed(const Song& s){
    if(!s.retainedPatterns.empty() || !s.retainedAudio.empty() || !s.retainedAutomation.empty())return true;
    for(const auto& row:s.tracks)
        if(row.emptyAudio || row.clips[0].pattern || row.clips[1].pattern)return true;
    return false;
}
std::vector<Pattern> patterns(const Song& song){
    std::vector<Pattern> rows;
    for(int t=0;t<MaxTracks;++t){
        const auto& tr=song.tracks[t];
        for(int i:{0,1}){
            const auto& c=tr.clips[i];
            if(c.notes.empty())continue;
            const auto id=c.sourceId();
            auto pos=std::find_if(rows.begin(),rows.end(),[&](const Pattern& p){return p.id==id;});
            if(pos==rows.end())rows.push_back({id,tr.placements[i].source,&c,{{t,i}}});
            else {
                // A shortened repeat on the first strip must not truncate
                // a new placement, or a duplicate, of the shared phrase.
                pos->source=std::max(pos->source,tr.placements[i].source);
                pos->uses.push_back({t,i});
            }
        }
    }
    for(const auto& p:song.retainedPatterns)rows.push_back({p.clip.id,p.source,&p.clip,{}});
    return rows;
}
bool sameSource(const SamplePtr& a,const SamplePtr& b){
    if(a==b)return true;
    if(!a || !b)return false;
    const auto& x=a->source;const auto& y=b->source;
    if(x.sha256.empty() || x.sha256!=y.sha256)return false;
    if(!x.identity.empty() || !y.identity.empty())return x.identity==y.identity;
    return !x.path.empty() && x.path==y.path;
}
std::vector<Audio> recordings(const Song& song){
    std::vector<Audio> rows;
    auto find=[&](const SamplePtr& sample){
        return std::find_if(rows.begin(),rows.end(),[&](const Audio& a){return sameSource(a.source,sample);});
    };
    auto collect=[&](const SampleSlot& slot,const std::string& name){
        auto it=find(slot.data);
        const auto& label=slot.region && !slot.region->label.empty()?slot.region->label:name;
        if(it==rows.end()){rows.push_back({slot.data,label});return &rows.back();}
        if(it->label.empty())it->label=label;
        return &*it;
    };
    for(const auto& tr:song.tracks){
        if(!tr.sample.data)continue;
        if(!tr.sample.region)++collect(tr.sample,tr.name)->samplers;
        for(int i=0;i<tr.audioCount();++i)++collect(tr.audioAt(i),tr.name)->clips;
    }
    for(const auto& a:song.retainedAudio)collect(a,{});
    // A sampler/oscillator reference counts even if its own track is muted.
    for(const auto& inst:song.rack.instruments)if(inst.kinu)
        for(const auto& osc:inst.kinu->osc)if(auto it=find(osc.audio);it!=rows.end())
            ++it->samplers;
    return rows;
}
bool syncLinked(Song& s,const Song& before) {
    // An edit to one placed pattern is local until the end of the gesture.
    // Re-number only the sibling projections. Never let a whole-slot removal
    // or a new, independent copy accidentally erase a linked source.
    struct Edit {
        const Clip* clip;
        int previous=0,extended=0;
    };
    std::map<int,Edit> changed;
    for(int t=0;t<MaxTracks;++t)for(int slot:{0,1}){
        auto& c=s.tracks[t].clips[slot];
        const auto& old=before.tracks[t].clips[slot];
        if(!c.pattern || old.pattern!=c.pattern || c.notes==old.notes)continue;
        const auto& previous=before.tracks[t].placements[slot];
        const auto& now=s.tracks[t].placements[slot];
        Edit edit{&c};
        if(previous.source==previous.length && now.source==now.length &&
           now.source>previous.source && now.valid(slot)){
            edit.previous=previous.source;
            edit.extended=now.source;
        }
        if(!changed.emplace(c.pattern,edit).second)return false;
    }
    if(changed.empty())return true;
    for(auto& tr:s.tracks)for(int slot:{0,1}){
        auto& c=tr.clips[slot];
        const auto it=changed.find(c.pattern);
        if(it==changed.end())continue;
        const auto& edit=it->second;
        if(&c!=edit.clip){
            if(!copyNotes(s,c,*edit.clip))return false;
            // Keep simple one-shots in step when adding a note beyond
            // the old phrase end. A trim stays trimmed, and a deliberate
            // loop keeps its own period. Never cover the next placement.
            auto& at=tr.placements[slot];
            if(edit.extended && at.source==edit.previous && at.length<=at.source){
                const int start=at.start(slot);
                const int other=1-slot;
                const int limit=!tr.clips[other].notes.empty() && tr.start(other)>start
                    ?tr.start(other):MaxSongTicks;
                if(at.source==at.length && edit.extended<=limit-start)at.length=edit.extended;
                at.source=edit.extended;
            }
        }
        if(c.notes.empty())c.pattern=0;
    }
    return true;
}
bool detachPattern(Song& song,int t,int i,bool releasingTrack) {
    if(t<0 || t>=MaxTracks || i<0 || i>=2)return false;
    auto& tr=song.tracks[t];auto& c=tr.clips[i];
    if(c.notes.empty())return false;
    bool last=true;
    if(c.pattern)for(auto& other:song.tracks)for(auto& slot:other.clips)
        if(&slot!=&c && slot.pattern==c.pattern)last=false;
    if(last){
        const bool reserve=!c.pattern && (!releasingTrack || t<LegacyTracks);
        if(song.retainedPatterns.size()>=MaxPlaylistClips || (reserve && song.nextId>=IdLimit))return false;
        song.retainedPatterns.push_back({{c.sourceId(),c.notes},tr.placements[i].source});
        if(reserve)c.id=song.nextId++;
    }
    clearSlot(tr,i);
    return true;
}
int duplicatePattern(Song& song,int id) {
    if(song.retainedPatterns.size()>=MaxPlaylistClips)return 0;
    for(const auto& p:patterns(song))if(p.id==id){
        if(song.nextId>=IdLimit-int(p.clip->notes.size()))return 0;
        Clip copy{song.nextId++,{}};
        if(!copyNotes(song,copy,*p.clip))return 0;
        const int result=copy.id;
        song.retainedPatterns.push_back({std::move(copy),p.source});
        return result;
    }
    return 0;
}
int placePattern(Song& song,int id,int t,int tick){
    if(t<0 || t>=MaxTracks || tick<0 || tick>=MaxSongTicks || tick%Step)return -1;
    auto& tr=song.tracks[t];
    if(!tr.active || tr.isAudio())return -1;
    for(const auto& p:patterns(song))if(p.id==id){
        const int end=tick+p.source;
        if(end>MaxSongTicks || song.nextId>=IdLimit-int(p.clip->notes.size()))return -1;
        int target=-1;
        for(int i:{0,1}){
            if(tr.clips[i].notes.empty()){if(target<0)target=i;}
            else if(tick<tr.end(i) && end>tr.start(i))return -1;
        }
        if(target<0)return -1;
        // A legacy independent placement used its slot ID as its public ID.
        // On first re-use, reserve that ID for the source and give the
        // physical slot a fresh ID. Audio events remain distinct per strip.
        if(!p.uses.empty() && !p.clip->pattern){
            const auto origin=p.uses.front();
            auto& first=song.tracks[origin.track].clips[origin.slot];
            first.pattern=id;first.id=song.nextId++;
        }
        auto& c=tr.clips[target];
        c.pattern=id;
        if(!copyNotes(song,c,*p.clip))return -1;
        tr.placements[target]={p.source,p.source,tick};
        if(p.uses.empty())std::erase_if(song.retainedPatterns,[&](const auto& a){return a.clip.id==id;});
        return target;
    }
    return -1;
}
bool deletePattern(Song& song,int id){
    if(id<=0)return false;
    bool removed=false;
    for(auto& tr:song.tracks)for(int i:{0,1}){
        const auto& c=tr.clips[i];
        if(!c.notes.empty() && c.sourceId()==id){clearSlot(tr,i);removed=true;}
    }
    return std::erase_if(song.retainedPatterns,[&](const auto& p){return p.clip.id==id;}) || removed;
}
bool detachAutomation(Song& s,int id) {
    if(s.retainedAutomation.size()>=MaxPlaylistClips)return false;
    auto it=std::find_if(s.automation.begin(),s.automation.end(),[&](const auto& a){return a.id==id;});
    if(it==s.automation.end())return false;
    s.retainedAutomation.push_back(*it);
    s.automation.erase(it);
    return true;
}
bool placeAutomation(Song& s,int id,int tick,int lane) {
    if(tick<0 || tick>=MaxSongTicks || s.automation.size()>=MaxPlaylistClips)return false;
    auto it=std::find_if(s.retainedAutomation.begin(),s.retainedAutomation.end(),[&](const auto& a){return a.id==id;});
    if(it==s.retainedAutomation.end())return false;
    auto clip=*it;
    if(!clip.reposition(tick,tick+(clip.end-clip.first),clip.target.key.orphan?-1:lane) ||
        !s.accepts(clip))return false;
    s.automation.push_back(std::move(clip));
    s.retainedAutomation.erase(it);
    return true;
}
bool deleteAutomation(Song& song,int id){
    auto match=[&](const auto& a){return a.id==id;};
    return std::erase_if(song.automation,match) || std::erase_if(song.retainedAutomation,match);
}
void forgetRetained(Song& song,const SamplePtr& source){
    std::erase_if(song.retainedAudio,[&](const auto& a){return sameSource(a.data,source);});
}
void rememberAudio(Song& s,SampleSlot old,const std::string& label){
    if(!old.data)return;
    for(const auto& tr:s.tracks){
        if(sameSource(tr.sample.data,old.data))return;
        for(const auto& slot:tr.extraAudio)if(sameSource(slot.data,old.data))return;
    }
    for(const auto& a:s.retainedAudio)if(sameSource(a.data,old.data))return;
    if(!old.region)old.region.emplace();
    if(old.region->label.empty())old.region->label=label;
    old.region->tick=0;
    s.retainedAudio.push_back(std::move(old));
}
bool detachAudio(Song& song,int t,int i){
    if(t<0 || t>=MaxTracks || i<0 || i>=song.tracks[t].audioCount())return false;
    auto& tr=song.tracks[t];
    auto old=tr.audioAt(i);
    removeRegion(tr,i);
    rememberAudio(song,std::move(old),tr.name);
    return true;
}
bool deleteAudio(Song& song,const SamplePtr& source){
    if(!source)return false;
    const auto rows=recordings(song);
    auto it=std::find_if(rows.begin(),rows.end(),[&](const auto& a){return sameSource(a.source,source);});
    if(it==rows.end() || it->samplers)return false;
    for(auto& tr:song.tracks)for(int i=tr.audioCount()-1;i>=0;--i)
        if(sameSource(tr.audioAt(i).data,source))removeRegion(tr,i);
    forgetRetained(song,source);
    return true;
}
} // namespace ayaori::assets
