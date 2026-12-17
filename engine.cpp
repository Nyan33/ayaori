// SPDX-License-Identifier: GPL-3.0-only
#include "engine.hpp"
#include "project_assets.hpp"
#include <map>
#include "src/devices/strip_motion.hpp"
#include "src/devices/sampler.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <tuple>

namespace ayaori {
Song::Song() {
    // Do not reserve IDs for extra slots: old songs can already use #7.
    for (int t=0;t<LegacyTracks;++t) activate(t);
}
Song Song::blank(int tempo) {
    Song empty;
    empty.bpm=tempo;
    for(auto& channel:empty.tracks)channel.active=false;
    return empty;
}
int Song::contentTicks() const {
    int last=std::max(0,audioHorizon(*this));
    for(const auto& track:tracks) if(track.active)
        for(int slot=0;slot<2;++slot)
            if(!track.clips[slot].notes.empty() && track.placements[slot].valid(slot))
                last=std::max(last,track.end(slot));
    for(const auto& clip:automation)last=std::max(last,clip.end);
    return last;
}
int Song::endTick() const {
    const int end=std::max(minimumTicks,contentTicks());
    return end>0 ? end : SongTicks;
}
bool Song::activate(int t) {
    if(t<0 || t>=int(tracks.size()))return false;
    auto& track=tracks[t];
    if(track.active)return true;
    const auto needed=std::count_if(track.clips.begin(),track.clips.end(),[](auto& c){return !c.id;});
    if(nextId>1000000000-needed)return false;
    for(auto& c:track.clips)if(!c.id)c.id=nextId++;
    track.active=true;
    return true;
}
bool Song::removeTrack(int t) {
    if (t<0 || t>=MaxTracks || !tracks[t].active) return false;
    // Check both slots before modifying either, even at the project limit.
    int ids=0,stored=0;
    for(const auto& p:assets::patterns(*this))if(!p.uses.empty() &&
            std::all_of(p.uses.begin(),p.uses.end(),[&](auto v){return v.track==t;})){
        ++stored;
        if(t<LegacyTracks && !p.clip->pattern)++ids;
    }
    if(nextId>1000000000-ids || retainedPatterns.size()+stored>MaxPlaylistClips)return false;
    for(int slot:{0,1})if(!tracks[t].clips[slot].notes.empty())assets::detachPattern(*this,t,slot,true);
    auto old=std::move(tracks[t].sample);
    auto extras=std::move(tracks[t].extraAudio);
    const auto label=tracks[t].name;
    orphanLegacy(t);
    orphanOwner(t);
    Track empty;
    // Keep the first three pairs reserved, with fresh IDs for any
    // independent sources now owned by the browser. Extra slots are
    // unallocated again; their IDs are retired rather than recycled.
    if (t<LegacyTracks)
        for (int i=0;i<2;++i) empty.clips[i].id=tracks[t].clips[i].id;
    tracks[t]=std::move(empty);
    assets::rememberAudio(*this,std::move(old),label);
    for(auto& extra:extras)assets::rememberAudio(*this,std::move(extra),label);
    for(auto& clip:retainedAutomation)if(clip.lane==t)clip.lane=-1;
    rack.instruments[t]={};
    rack.bus[t]={};
    rack.routing.outputs[t]=1;
    // A clip's physical playlist row can differ from its parameter owner.
    // Preserve foreign automation, returning it to its implicit owner row.
    for (auto& clip:automation) if (clip.lane==t) clip.lane=-1;
    return true;
}
int Song::freeTrack() const noexcept {
    for(int t=0;t<int(tracks.size());++t)if(!tracks[t].active)return t;
    return -1;
}
void Song::duplicate(int track, int from) {
    if (!tracks.at(track).active) throw std::invalid_argument("Inactive track");
    auto& clips = tracks.at(track).clips;
    auto copy = clips.at(from);
    copy.id = nextId++;
    copy.pattern=0;
    for (auto& note : copy.notes) note.id = nextId++;
    clips.at(1 - from) = std::move(copy);
    tracks[track].placements[1-from].source=tracks[track].placements[from].source;
}
SlideCapabilities slideCapabilities(const Song& s, int track) noexcept {
    if (track < 0 || track >= MaxTracks || !s.tracks[track].active || s.tracks[track].external.binding ||
        s.rack.instruments[track].midiPort) return {};
    if(const auto& a=s.tracks[track].ay.binding)return {a->glide,false,false,false};
    // The percussion generator has no sustained pitched oscillator. External
    // plug-ins must opt in via a proven per-note backend, never channel bend.
    if (s.rack.instruments[track].enabled || s.tracks[track].sample.data || s.tracks[track].source(track)!=0)
        return {true,true,true,true};
    return {};
}
bool supportsSlides(const Song& s, int track) noexcept {
    return slideCapabilities(s,track).pitch;
}

// Labels cross the Qt/core boundary as UTF-8. Reject broken sequences,
// surrogates and control bytes rather than changing a name on reopen.
static bool validLabel(std::string_view text,size_t limit=192,bool multiline=false) noexcept {
    if (text.size()>limit) return false;
    while (!text.empty()) {
        const auto first=static_cast<unsigned char>(text.front());
        text.remove_prefix(1);
        if (multiline && (first=='\n' || first=='\t'))continue;
        if (first<32 || first==127) return false;
        if (first<128) continue;
        if (first<0xc2 || first>0xf4) return false;
        const int remaining=first<0xe0 ? 1 : first<0xf0 ? 2 : 3;
        if (text.size()<std::size_t(remaining)) return false;
        const auto second=static_cast<unsigned char>(text.front());
        if ((first==0xe0 && second<0xa0) || (first==0xed && second>=0xa0) ||
            (first==0xf0 && second<0x90) || (first==0xf4 && second>=0x90)) return false;
        for (int i=0;i<remaining;++i)
            if ((text[i]&0xc0)!=0x80) return false;
        text.remove_prefix(remaining);
    }
    return true;
}

bool ProjectInfo::valid() const noexcept {
    auto number=[](int n,int total){
        return n>=0 && n<=9999 && total>=0 && total<=9999 && (!total || (n && n<=total));
    };
    if(int(card)<0 || card>Card::Never || !number(track,tracks) || !number(disc,discs))return false;
    for(auto f:fields){
        const auto& text=this->*f;
        if(!validLabel(text,MaxField) || (!text.empty() && text.find_first_not_of(' ')==std::string::npos))
            return false;
    }
    return validLabel(notes,MaxNotes,true);
}

bool ControlInfo::valid() const noexcept {
    if(name.empty() || !validLabel(name) || !validLabel(unit) || unit.size()>48 ||
       !validLabel(identity) || !validLabel(source) || !std::isfinite(minimum) ||
       !std::isfinite(maximum) || !std::isfinite(initial) || !(minimum<maximum) ||
       minimum < -1e15 || maximum>1e15 || initial<minimum || initial>maximum ||
       steps<0 || steps>ControlScale)return false;
    return !steps || std::abs(native(encode(initial))-initial)<=1e-8*(maximum-minimum);
}

namespace {
bool hasSlideNotes(const Clip& clip) noexcept {
    return std::any_of(clip.notes.begin(),clip.notes.end(),[](const auto& n){return n.slideNote;});
}
// Resolve only the source, never its repeated arrangement length. This sweep
// is also the budget preflight: one bounded sort, no heap allocations or tick
// buffers. Ordinary notes retain file order for downstream floating-point sums.
template<class Emit>
const char* eachColorTarget(const Track& track,const Clip& clip,int prefix,int period,Emit emit) noexcept(noexcept(emit(0,Slide{}))){
    if(!hasSlideNotes(clip))return nullptr;
    if(clip.notes.size()>MaxNotes)return "Too many notes in this pattern.";
    std::array<uint16_t,MaxNotes> order;
    int count=0;
    for(size_t i=0;i<clip.notes.size();++i){
        const auto& n=clip.notes[i];
        if(n.colorGroup<0 || n.colorGroup>=NoteGroups)return "Choose a note group between 1 and 16.";
        if(n.tick<0 || n.tick>=MaxSongTicks || n.length<1 || n.length>MaxSongTicks-n.tick ||
           n.pitch<LowestKey || n.pitch>HighestKey)return "A note falls outside the available range.";
        if(n.tick>=prefix && n.tick<period)order[count++]=uint16_t(i);
    }
    std::sort(order.begin(),order.begin()+count,[&](auto ia,auto ib){
        const auto& a=clip.notes[ia];const auto& b=clip.notes[ib];
        if(a.tick!=b.tick)return a.tick<b.tick;
        if(a.slideNote!=b.slideNote)return !a.slideNote;
        return ia<ib;
    });
    struct Voice {int index,key,oldCursor,extra;};
    std::array<Voice,12> held{};
    std::array<int,NoteGroups> freeAt{};
    int active=0;
    for(int k=0;k<count;++k){
        const int index=order[k];
        const auto& n=clip.notes[index];
        // Note-off wins at a common tick. Attacks come next, then targets.
        for(int i=active-1;i>=0;--i){
            const auto& old=clip.notes[held[i].index];
            if(old.tick+old.length<=n.tick)held[i]=held[--active];
        }
        if(!n.slideNote){
            if(track.ay.command(n.pitch))continue;
            if(active>=int(held.size()))return "More than twelve simultaneous voices.";
            held[active++]={index,n.pitch,0,0};
            continue;
        }
        if(track.ay.command(n.pitch))return "A slide cannot point to an articulation key.";
        if(!n.slides.empty())return "A slide cannot contain another slide.";
        auto& next=freeAt[n.colorGroup];
        if(n.tick<next)return "Overlapping slide targets in the same group. Move one or change its group.";
        next=n.tick+n.length;
        int highest=-1;
        for(int i=0;i<active;++i){
            auto& v=held[i];
            const auto& owner=clip.notes[v.index];
            if(owner.colorGroup!=n.colorGroup)continue;
            // Keep old, explicitly attached slides and their inherited
            // values intact. Never guess which of two overlapping edits won.
            while(v.oldCursor<int(owner.slides.size())){
                const auto& g=owner.slides[v.oldCursor];
                const auto first=int64_t(owner.tick)+g.offset;
                if(first>=next)break;
                if(first+g.length>n.tick)return "This target overlaps an attached slide. Move it or choose another group.";
                if(g.pitch!=-1){
                    if(g.pitch<LowestKey || g.pitch>HighestKey)return "Attached slide outside the playable range.";
                    v.key=g.pitch;
                }
                ++v.oldCursor;
            }
            if(owner.slides.size()+v.extra>=MaxSlides)return "A held voice cannot take more than 64 slides.";
            highest=std::max(highest,v.key);
        }
        if(highest<0)continue; // a silent, editable target in a rest
        const int delta=n.pitch-highest;
        for(int i=0;i<active;++i){
            auto& v=held[i];
            const auto& owner=clip.notes[v.index];
            if(owner.colorGroup!=n.colorGroup)continue;
            v.key+=delta;
            if(v.key<LowestKey || v.key>HighestKey || track.ay.command(v.key))
                return "This chord slide would leave the playable range or enter an articulation key.";
            ++v.extra;
            // Do not truncate duration here. At a note-off or loop seam the
            // curve must stop at its original slope, not race to the target.
            Slide addition{n.tick-owner.tick,n.length,v.key};
            if(!track.ay.binding){
                addition.fine=n.fine;addition.pan=n.pan;addition.volume=n.velocity;
            }
            emit(v.index,addition);
        }
    }
    return nullptr;
}
int prefixTicks(const Track& tr,int slot) noexcept {
    const auto& p=tr.placements[slot];
    if(!p.valid(slot) || !tr.placements[0].valid(0))return 0;
    const int first=tr.visibleStart(slot);
    if(first>=tr.end(slot))return 0;
    return (first-tr.start(slot))%p.source;
}
}
const char* noteGroupError(const Song& s) noexcept {
    auto ignore=[](int,Slide) noexcept {};
    for(int t=0;t<MaxTracks;++t){
        const auto& row=s.tracks[t];
        for(int slot=0;slot<2;++slot){
            const auto& clip=row.clips[slot];
            if(!hasSlideNotes(clip))continue;
            if(!slideCapabilities(s,t).pitch)return "This instrument does not support independent pitch slides.";
            if(const auto* err=eachColorTarget(row,clip,0,MaxSongTicks,ignore))return err;
            // A can mask the highest voice only in B's first exposed pass.
            // Re-evaluate that chord independently of subsequent passes.
            if(const int offset=prefixTicks(row,slot))
                if(const auto* err=eachColorTarget(row,clip,offset,row.placements[slot].source,ignore))return err;
        }
    }
    return nullptr;
}
Clip soundingClip(const Track& tr,int slot,int prefix){
    const auto& source=tr.clips[slot];
    const int period=tr.placements[slot].source;
    Clip out{source.id,{}};
    if(source.notes.size()>MaxNotes)return out;
    out.notes.reserve(source.notes.size());
    std::array<uint16_t,MaxNotes> where{};
    for(size_t i=0;i<source.notes.size();++i){
        const auto& n=source.notes[i];
        if(n.slideNote || n.tick<prefix || n.tick>=period)continue;
        where[i]=uint16_t(out.notes.size());
        out.notes.push_back(n);
    }
    auto attach=[&](int owner,const Slide& extra){
        auto& v=out.notes[where[owner]].slides;
        auto at=std::lower_bound(v.begin(),v.end(),extra.offset,
                                [](const auto& g,int offset){return g.offset<offset;});
        v.insert(at,extra);
    };
    if(const auto* err=eachColorTarget(tr,source,prefix,period,attach))throw std::invalid_argument(err);
    return out;
}

namespace {
// A tiny manifest can encode millions of repeated attacks. Charge only
// occupied notes, active layers and actual slide spans; empty time is free.
// Stable scheduling units (not sizeof/STL-dependent wire validation) model
// the plan and prepared voice lanes, not process RSS or imported sample PCM.
constexpr uint64_t MaxScheduleBytes=384ull*1024*1024;
struct ScheduleCost {
    uint64_t bytes=0;
    size_t attacks=0,sends=0;
};
int slideSegments(const Note& n,int played,bool tempo) noexcept {
    int segments=0;
    for(const auto& g:n.slides) {
        if(g.offset<0 || g.offset>=played || g.length<=0)break;
        const int span=std::min(g.length,played-g.offset);
        segments+=tempo ? span/(Step/4) : 1;
    }
    return segments;
}
ScheduleCost estimate(const Song& s) noexcept {
    ScheduleCost cost;
    // A single short recording can be placed hundreds of times. Its PCM
    // stays shared, but independent formant edits can each materialize a
    // full float buffer. Charge unique analyses before attempting to open.
    std::array<const SampleSlot*,MaxAudioClips> colour{};
    int colours=0;
    const bool tempo=s.find(Tempo)!=nullptr;
    for(int t=0;t<MaxTracks;++t) {
        const auto& row=s.tracks[t];
        if(!row.active || !row.placements[0].valid(0) || !row.placements[1].valid(1))continue;
        for(int i=0;i<row.audioCount();++i){
            const auto& slot=row.audioAt(i);
            if(!slot.region || !slot.data || !slot.valid())continue;
            const auto& r=*slot.region;
            if(r.mode!=AudioMode::Resample && (r.cents || r.fit!=AudioFit::Original))
                cost.bytes+=32ull*(16384+512*r.repeats);
            if(r.mode!=AudioMode::Vocal || r.formant==r.cents || slot.frames()<slot.data->rate/100)continue;
            auto same=[&](const SampleSlot* previous){
                const auto& p=*previous->region;
                return previous->data==slot.data && previous->first==slot.first && previous->last==slot.last &&
                       p.formant-p.cents==r.formant-r.cents;
            };
            if(std::none_of(colour.begin(),colour.begin()+colours,same)){
                if(colours==MaxAudioClips)return {MaxScheduleBytes+1};
                colour[colours++]=&slot;
                cost.bytes+=4ull*slot.frames()*slot.data->channels;
            }
        }
        const auto& inst=s.rack.instruments[t];
        const auto* preset=inst.enabled && inst.font ? inst.font->find(inst.bank,inst.program) : nullptr;
        const bool scheduled=!row.external.binding && (!row.mute || s.find({Param::Mute,t+1}));
        // Every change can re-open at most 12 held notes, even in a dense
        // stepped envelope. Charge the allocation bound before expanding.
        if(inst.midiPort && inst.enabled)
            for(const auto& clip:s.automation)
                if(clip.target==Target{Param::Mute,t+1})cost.bytes+=96ull*12*clip.keys.size();
        for(int slot=0;slot<2;++slot) {
            const int period=row.placements[slot].source;
            const int visible=row.visibleStart(slot),end=row.end(slot);
            // Project the same bounded source sweep as playback without
            // allocating projected notes. Charge the worst extra curve for
            // each touched voice, but never count a target as an attack.
            const auto& source=row.clips[slot];
            auto charge=[&](int owner,const Slide& g) noexcept {
                if(cost.bytes>MaxScheduleBytes)return;
                const auto& n=source.notes[owner];
                const int start=row.start(slot);
                int first=start+n.tick;
                if(first<visible)first+=((visible-first+period-1)/period)*period;
                if(first+g.offset>=end)return;
                const int copies=1+(end-1-first-g.offset)/period;
                const int played=std::min(n.length,period-n.tick);
                auto segments=[&](int length){
                    const int span=std::min(g.length,length-g.offset);
                    if(span<=0)return uint64_t(0);
                    return uint64_t(1+(tempo?span/(Step/4):1));
                };
                const int last=std::min(played,end-first-(copies-1)*period);
                cost.bytes+=96ull*((copies-1)*segments(played)+segments(last));
            };
            if(eachColorTarget(row,source,0,period,charge))cost.bytes=MaxScheduleBytes+1;
            if(cost.bytes>MaxScheduleBytes)return cost;
            for(const auto& note:source.notes) {
                if(note.slideNote)continue;
                if(note.tick<0 || note.tick>=period || note.length<=0)continue;
                int first=row.start(slot)+note.tick;
                if(first<visible)first+=((visible-first+period-1)/period)*period;
                if(first>=end)continue;
                const int count=1+(end-1-first)/period;
                if(scheduled) {
                    if(!inst.midiPort)cost.attacks+=count;
                    else if(inst.enabled)cost.sends+=count;
                }
                // Tone, on/off pair, index; then synth or matching SF2 lanes,
                // including a temporary preparation copy and lane growth.
                uint64_t unit=128;
                if(inst.enabled && inst.kinu)unit+=512;
                if(preset) {
                    int layers=0;
                    for(const auto& zone:preset->zones)
                        if(zone.matches(note.pitch,note.velocity) && ++layers==devices::Sampler::LayerLimit)break;
                    unit+=96+320*layers;
                }
                if(note.pan || note.fine || !note.slides.empty())unit+=96;
                cost.bytes+=unit*count;
                if(!note.slides.empty()) {
                    const int played=std::min(period-note.tick,note.length);
                    const int last=std::min(played,end-first-(count-1)*period);
                    cost.bytes+=96ull*((count-1)*uint64_t(slideSegments(note,played,tempo))+
                                       slideSegments(note,last,tempo));
                }
                if(cost.bytes>MaxScheduleBytes)return cost;
            }
        }
    }
    return cost;
}
}
bool Song::withinRenderBudget() const noexcept {
    return estimate(*this).bytes<=MaxScheduleBytes;
}
bool Song::valid() const {
    if(!storage.valid())return false;
    if(!info.valid())return false;
    for(auto& g:rack.routing.groups)if(!validLabel(g.name))return false;
    if(scaleRoot<0 || scaleRoot>=12 || scaleMode<0 || scaleMode>15)return false;
    if(minimumTicks<0 || minimumTicks>MaxSongTicks || minimumTicks%Step)return false;
    if ((cycle!=Cycle{} && !cycle.valid()) || !meter.valid() || master<0 || master>100 || !rack.valid() || bpm < 60 || bpm > 200 || nextId < 1 || nextId > 1000000000) return false;
    std::set<int> ids;
    auto fresh = [&](int id) { return id > 0 && id < nextId && ids.insert(id).second; };
    if (automation.size() > MaxPlaylistClips) return false;
    for (auto& clip : automation) {
        if (!fresh(clip.id) || !accepts(clip)) return false;
        if (isKinu(clip.target.param)&&!rack.instruments[clip.target.owner-1].kinu)return false;
    }
    auto validNotes=[&](const Clip& clip,const Track& track,SlideCapabilities caps){
        if (!fresh(clip.id) || clip.notes.size() > MaxNotes) return false;
        // Note timestamps are PPQ ticks. Placement and loop boundaries still use Step.
        // Sort note endpoints, not time cells. A rest of a thousand bars
        // costs nothing; note-offs precede attacks at a shared tick.
        std::vector<std::pair<int,int>> changes;
        changes.reserve(2*clip.notes.size());
        for (auto& n : clip.notes) {
            if (!fresh(n.id) || n.pitch < LowestKey || n.pitch > HighestKey ||
                n.colorGroup < 0 || n.colorGroup >= NoteGroups ||
                n.velocity < (n.slideNote && caps.volume ? 0 : 1) ||
                n.velocity > 127 || n.tick < 0 || n.tick >= MaxSongTicks ||
                n.length < 1 || n.length > MaxSongTicks - n.tick ||
                n.slides.size() > MaxSlides) return false;
            if(track.ay.command(n.pitch) && !n.slides.empty())return false;
            if ((n.fine && !caps.fine) || n.fine < -1200 || n.fine > 1200 ||
                (n.pan && !caps.pan) || n.pan < -100 || n.pan > 100) return false;
            int after = 0;
            for (const auto& g : n.slides) {
                if (g.offset < after || g.offset > n.length ||
                    g.length < 1 || g.length > n.length-g.offset ||
                    (g.pitch != -1 && (!caps.pitch || track.ay.command(g.pitch) || g.pitch < LowestKey || g.pitch > HighestKey)) ||
                    (g.fine && (!caps.fine || *g.fine < -1200 || *g.fine > 1200)) ||
                    (g.pan && (!caps.pan || *g.pan < -100 || *g.pan > 100)) ||
                    (g.volume && (!caps.volume || *g.volume < 0 || *g.volume > 127)) ||
                    (g.pitch == -1 && !g.fine && !g.pan && !g.volume)) return false;
                after = g.offset + g.length;
            }
            if(n.slideNote)continue;
            changes.emplace_back(n.tick,1);
            changes.emplace_back(n.tick+n.length,-1);
        }
        std::sort(changes.begin(),changes.end());
        int held=0;
        for(const auto& change:changes){
            held+=change.second;
            if(held>12)return false;
        }
        return true;
    };
    if(retainedPatterns.size()>MaxPlaylistClips || retainedAutomation.size()>MaxPlaylistClips ||
       retainedAudio.size()>MaxAudioClips)return false;
    Track neutral;
    size_t notesStored=0,slidesStored=0;
    for(const auto& p:retainedPatterns){
        if(p.clip.pattern || p.clip.notes.empty() || !Placement{p.source}.valid(0) ||
           !validNotes(p.clip,neutral,{true,true,true,true}) ||
           eachColorTarget(neutral,p.clip,0,MaxSongTicks,[](int,Slide){}))return false;
        notesStored+=p.clip.notes.size();
        for(const auto& n:p.clip.notes)slidesStored+=n.slides.size();
        if(notesStored>2*MaxTracks*MaxNotes || slidesStored>2*MaxTracks*MaxNotes)return false;
    }
    for(const auto& a:retainedAutomation){
        if(!fresh(a.id) || !a.valid() || (bound(a.target) && !validControl(a)))return false;
        if(a.target.owner && !tracks[a.target.owner-1].active)return false;
        if(isKinu(a.target.param) && !rack.instruments[a.target.owner-1].kinu)return false;
        if(a.lane>=0 && !tracks[a.lane].active)return false;
    }
    std::map<int,const Clip*> linked;
    int clips=0;
    size_t pcm=0;
    std::set<const Sample*> sources;
    for (int t = 0; t < int(tracks.size()); ++t) {
        const auto& track = tracks[t];
        if(track.generator < -1 || track.generator>2)return false;
        if(!validLabel(track.name))return false;
        if (!track.active) {
            if(rack.routing.outputs[t]!=1)return false;
            // An unoccupied slot cannot hide notes, media, disabled devices,
            // mixer edits or inserts. Only the original slots reserve clip IDs.
            Track empty;
            if (t<LegacyTracks) {
                for (int i=0;i<2;++i) {
                    const int id=track.clips[i].id;
                    if (!fresh(id)) return false;
                    empty.clips[i].id=id;
                }
            }
            if (track!=empty || rack.instruments[t]!=devices::Instrument{} ||
                rack.bus[t]!=devices::FxBus{}) return false;
            continue;
        }
        if (!track.sample.valid() || !track.external.valid() || !track.externalFx.valid() || track.balance<0 || track.balance>100 ||
            !track.validPlacements()) return false;
        if(track.extraAudio.size()>=MaxAudioClips || (!track.extraAudio.empty() && !track.sample.region))return false;
        clips+=track.audioCount();
        if(clips>MaxAudioClips)return false;
        for(int i=0;i<std::max(1,track.audioCount());++i){
            const auto& clip=track.audioAt(i);
            if(i && (!clip.region || !clip.valid()))return false;
            if(clip.region && !validLabel(clip.region->label))return false;
            if(clip.data && sources.insert(clip.data.get()).second)pcm+=clip.data->pcm.size();
        }
        // Keep the original aggregate inline PCM budget for a portable song.
        if(pcm>size_t(MaxTracks)*MaxPcmSamples)return false;
        if(track.emptyAudio && (track.sample.data || track.ay.binding || rack.instruments[t].midiPort))return false;
        if (track.isAudio() && (track.external.binding || rack.instruments[t].enabled ||
            !track.clips[0].notes.empty() || !track.clips[1].notes.empty()))return false;
        if (const auto& a=track.ay.binding; a && (!a->valid() || track.sample.data ||
            track.external.binding || track.externalFx.source.binding || rack.instruments[t]!=devices::Instrument{}))return false;
        if (rack.instruments[t].midiPort && (track.sample.data || track.external.binding ||
            track.externalFx.source.binding))return false;
        if (track.gain < 0 || track.gain > 100) return false;
        for (auto& clip : track.clips) {
            if(!validNotes(clip,track,slideCapabilities(*this,t)))return false;
            if(clip.pattern){
                if(clip.notes.empty())return false;
                const auto [it,inserted]=linked.emplace(clip.pattern,&clip);
                if(inserted){
                    if(!fresh(clip.pattern))return false;
                }else{
                    const auto& original=it->second->notes;
                    if(original.size()!=clip.notes.size())return false;
                    for(size_t j=0;j<original.size();++j){
                        const auto& a=original[j];const auto& b=clip.notes[j];
                        if(std::tie(a.tick,a.length,a.pitch,a.velocity,a.slides,a.fine,a.pan,a.colorGroup,a.slideNote)!=
                           std::tie(b.tick,b.length,b.pitch,b.velocity,b.slides,b.fine,b.pan,b.colorGroup,b.slideNote))
                            return false;
                    }
                }
            }
        }
    }
    for(const auto& slot:retainedAudio){
        if(!slot.data || !slot.region || slot.region->tick || !validLabel(slot.region->label) ||
           !slot.valid() || !sources.insert(slot.data.get()).second)return false;
        pcm+=slot.data->pcm.size();
        if(pcm>size_t(MaxTracks)*MaxPcmSamples)return false;
    }
    // A surviving Missing lane can outlive its first clip. That deleted
    // id is reserved by nextId; an id belonging to a note or placement is
    // never a legal orphan anchor.
    for(const auto* pool:{&automation,&retainedAutomation})for(const auto& clip:*pool){
        const auto id=clip.target.key.orphan;
        if(id && ids.contains(id) && !clipById(id) &&
           std::none_of(retainedAutomation.begin(),retainedAutomation.end(),[&](const auto& a){return a.id==id;}))return false;
    }
    return audioHorizon(*this)>=0 && !noteGroupError(*this) && withinRenderBudget();
}
bool History::commit(const Song& before) {
    if (before == song) return false;
    if(!assets::syncLinked(song,before)){song=before;return false;}
    if(song.rack.valid())song.orphanMissing(before);
    if (!song.valid()) { song = before; return false; }
    if (past.size() == 100) past.erase(past.begin());
    past.push_back(before);
    // Control thread only: adjacent knob edits share the immutable bank.
    // Avoid retaining 100 distinct large imports. Always keep the latest edit
    // undoable even if its former banks exceed the history budget.
    std::set<const devices::SoundFont*> kept;
    for (auto& i : song.rack.instruments) if (i.font) kept.insert(i.font.get());
    // Cover snapshots share immutable PNGs. Charge a previous import
    // only once even if many subsequent edits retained the same picture.
    std::set<const char*> artwork;
    if(song.info.cover)artwork.insert(song.info.cover.png().data());
    constexpr size_t artBudget=64u*1024*1024;
    size_t bytes=0,artBytes=0;
    for (size_t j = past.size(); j > 0; --j) {
        const auto png=past[j-1].info.cover.png();
        if(!png.empty() && artwork.insert(png.data()).second)artBytes+=png.size();
        for (auto& i : past[j-1].rack.instruments) {
            if (i.font && kept.insert(i.font.get()).second) bytes += i.font->bytes().size();
        }
        if ((bytes>devices::SoundFont::MaxFileBytes || artBytes>artBudget) && j!=past.size()) {
            past.erase(past.begin(),past.begin()+j);
            break;
        }
    }
    future.clear();
    return true;
}
bool History::undo() {
    if (past.empty()) return false;
    future.push_back(std::move(song));
    song = std::move(past.back()); past.pop_back(); return true;
}
bool History::redo() {
    if (future.empty()) return false;
    past.push_back(std::move(song));
    song = std::move(future.back()); future.pop_back(); return true;
}
Song demo() {
    Song s;
    auto add = [&](int track, int step, int len, int pitch, int velocity) {
        s.tracks[track].clips[0].notes.push_back({s.nextId++, step * Step, len * Step, pitch, velocity});
    };
    constexpr int root[] = {41, 44, 39, 37};
    constexpr int lead[][5] = {{60,63,65,68,67}, {63,67,68,72,70}, {67,65,63,62,58}, {61,65,68,67,63}};
    for (int bar = 0; bar < 4; ++bar) {
        int base = bar * 16;
        for (int i : {0, 7, 10}) add(0, base+i, 2, 36, i ? 93 : 119);
        for (int i : {4, 12}) add(0, base+i, 2, 38, 99);
        for (int i = 0; i < 16; i += 2) add(0, base+i, 1, 42, (i%4 ? 72 : 39));
        int bass = root[bar];
        add(1, base, 5, bass, 108); add(1, base+7, 2, bass+12, 72);
        add(1, base+10, 3, bass, 93); add(1, base+14, 2, bass+7, 78);
        constexpr int rhythm[] = {0, 3, 6, 10, 14}, length[] = {3, 2, 3, 4, 2};
        for (int j = 0; j < 5; ++j)
            add(2, base+rhythm[j], length[j], lead[bar][j], 105 - ((j*17+bar*7)%41));
    }
    for (int i = 0; i < LegacyTracks; ++i) s.duplicate(i, 0);
    s.tracks[1].clips[1].notes.back().pitch = 41;
    auto& ending = s.tracks[2].clips[1].notes;
    ending.back().pitch = 65;
    ending[ending.size()-2].pitch = 72;
    return s;
}
int frameAt(int tick, int bpm, int rate) {
    return int((int64_t(tick) * rate * 60 + bpm * PPQ / 2) / (bpm * PPQ));
}
static constexpr double Tau = 6.283185307179586;
static Tone tone(int first, int end, int track, int pitch, double level) {
    return {first, end, track, pitch, level, Tau * 440.0 * std::exp2((pitch-69)/12.0)};
}
double PitchCurve::Segment::at(int age) const noexcept {
    if (age >= end) return phaseEnd + (age-end) * ratioEnd;
    const int n = age - first;
    return phase + ratio * (slope ? std::expm1(slope*n)/slope : n);
}

void PitchCurve::Expression::apply(double& left, double& right) const noexcept {
    const double full = std::max(left,right);
    if (pan > 0) {
        left *= 1-pan;
        right += (full-right)*pan;
    } else {
        right *= 1+pan;
        left += (full-left)*-pan;
    }
    left *= volume;
    right *= volume;
}

PitchCurve::Position PitchCurve::position(int age) const noexcept {
    auto it = std::upper_bound(segments.begin(),segments.end(),age,
        [](int f, const Segment& k){ return f < k.first; });
    if (it == segments.begin()) return {age * initialRatio,initialMix};
    const auto& g = *--it;
    if (age >= g.end) return {g.at(age),g.endMix};
    const double f = double(age-g.first)/(g.end-g.first);
    return {g.at(age),{std::lerp(g.startMix.volume,g.endMix.volume,f),
                       std::lerp(g.startMix.pan,g.endMix.pan,f)}};
}

double PitchCurve::at(int age) const noexcept { return position(age).phase; }

static std::shared_ptr<const PitchCurve> glide(const Note& n, int tick, int played, const ClockMap& clock) {
    if (n.slides.empty() && !n.fine && !n.pan) return {};
    auto curve = std::make_shared<PitchCurve>();
    curve->segments.reserve(slideSegments(n,played,!clock.boundaries.empty()));
    const int first = clock.frame(tick);
    int key = n.pitch, fine = n.fine, pan = n.pan, volume = n.velocity;
    curve->initialRatio = std::exp2(fine / 1200.);
    curve->initialMix = {1,pan / 100.};
    for (const auto& g : n.slides) {
        // Repeat or placement boundaries can truncate a note, including the
        // middle of a slide. Keep its original slope and stop at note-off.
        const int span=std::min(g.length,played-g.offset);
        if (span<=0) break;
        const int start = tick + g.offset;
        const double pitch0 = key + fine / 100.;
        const double volume0 = volume, pan0 = pan;
        if (g.pitch != -1) key = g.pitch;
        fine = g.fine.value_or(fine);
        pan = g.pan.value_or(pan);
        volume = g.volume.value_or(volume);
        // The original note-on velocity selects the sample layer once. A
        // new volume only scales its amplitude; it cannot start another voice.
        const double pitch1 = key + fine / 100.;
        const int segment = clock.boundaries.empty() ? span : Step/4;
        for (int i = 0; i < span; i += segment) {
            const int a = clock.frame(start+i) - first;
            const int b = clock.frame(start+i+segment) - first;
            const double f = double(i+segment)/g.length;
            const double last = std::lerp(pitch0,pitch1,f);
            const double r0 = curve->segments.empty() ? curve->initialRatio : curve->segments.back().ratioEnd;
            const double r1 = std::exp2((last-n.pitch)/12.);
            const double slope = std::log(r1/r0)/(b-a);
            const auto prior = curve->position(a);
            const double phase = prior.phase;
            const double endPhase = phase + r0 * (slope ? std::expm1(slope*(b-a))/slope : b-a);
            PitchCurve::Expression mix{std::lerp(volume0,double(volume),f)/n.velocity,
                                       std::lerp(pan0,double(pan),f)/100.};
            curve->segments.push_back({a,b,phase,r0,slope,endPhase,r1,prior.expression,mix});
        }
    }
    return curve;
}

namespace devices {
void MidiSchedule::finish(Records steps) {
    // All tracks feed one immutable schedule. A source after the receiving
    // bus is therefore no different from a source before it. If a mute lifts
    // during a chord, restore the original note order, not drawing order.
    std::sort(steps.begin(),steps.end(),[](const Stamp& a,const Stamp& b) {
        const auto& x=a.message;
        const auto& y=b.message;
        return std::tie(x.offset,x.kind,a.onset,x.track,x.id) <
               std::tie(y.offset,y.kind,b.onset,y.track,y.id);
    });
    peak=0;
    int through=0;
    std::size_t first=0;
    for(std::size_t i=0;i<steps.size();++i) {
        auto& step=steps[i];
        step.through=through=std::max(through,step.end);
        while(steps[first].message.offset<=step.message.offset-MidiBlockFrames)++first;
        peak=std::max(peak,int(i-first+1));
    }
    if(!steps.empty())records=std::make_shared<const Records>(std::move(steps));
    else records.reset();
}
} // namespace devices

// The fader does not scale MIDI velocity. Only actual Mute changes gate
// attacks. Reopen notes still held when Mute is lifted; a held final key
// also applies in a gap before the next automation clip.
template<class Emit>
static void midiGates(const Song& song,int t,const GainMap& map,Emit emit) {
    const auto& keys=map.mute;
    forEachPlacedNote(song,t,[&](const Note& n,int tick,int length) {
        const int stop=tick+length;
        auto it=std::upper_bound(keys.begin(),keys.end(),tick,
                                 [](int v,const Key& k){return v<k.tick;});
        bool muted=(it==keys.begin() ? song.tracks[t].mute : (it-1)->value!=0);
        int start=tick;
        while(it!=keys.end() && it->tick<stop) {
            const int edge=it->tick;
            do {++it;} while(it!=keys.end() && it->tick==edge);
            if(muted==((it-1)->value!=0))continue;
            if(!muted)emit(n,tick,start,edge);
            start=edge;
            muted=!muted;
        }
        if(!muted)emit(n,tick,start,stop);
    });
}

Plan compile(const Song& s, int rate, int minimumTicks) {
    if (!s.valid() || rate < 8000 || rate > 192000 || minimumTicks<0 || minimumTicks>MaxSongTicks) throw std::invalid_argument("Invalid song or rate");
    Plan plan{};
    plan.rate = rate;
    plan.master=s.master;
    plan.motion=prepareControls(s);
    plan.rack=s.rack;
    plan.endTick=std::max(s.endTick(),minimumTicks);
    const bool routed=s.rack.hasMidiRouting();
    if(plan.endTick>SongTicks || routed) {
        const auto cost=estimate(s);
        if(cost.attacks>Plan::TrackIndex::Width)plan.tones.reserve(cost.attacks);
        if(cost.attacks+cost.sends>Plan::TrackIndex::Width)plan.events.reserve((cost.attacks+cost.sends)*2);
    }
    plan.clock = timeline(s,rate,plan.endTick);
    plan.frames = plan.clock.frame(plan.endTick);
    plan.cycleFirst=plan.clock.frame(s.cycle.first);
    plan.cycleEnd=s.cycle==Cycle{} ? plan.frames : plan.clock.frame(s.cycle.end);
    for (int t = 0; t < MaxTracks; ++t) {
        const auto& track = s.tracks[t];
        if (!track.active) continue;
        plan.active[t]=true;
        plan.generator[t]=track.source(t);
        plan.samples[t] = track.sample;
        plan.usesAy[t]=bool(track.ay.binding);
        plan.usesVst[t]=bool(track.external.binding);
        plan.vstMix[t]=track.externalFx.enabled()?track.externalFx.mix:0;
        plan.vstGain[t]=track.mute?0:track.gain;
        plan.balance[t] = track.balance;
        if (track.mute && !s.find({Param::Mute,t+1})) continue;
        plan.gains[t] = levels(s,t,plan.clock);
        if(plan.usesVst[t] || plan.usesAy[t])continue;
        if(track.sample.region){
            plan.audio[t]=prepareLane(track,plan.clock,s.autoCrossfade);
            continue;
        }
        if(const auto& inst=plan.rack.instruments[t];inst.midiPort) {
            if(inst.enabled)forEachPlacedNote(s,t,[&](const Note& n,int tick,int length) {
                // Keep chronological note markers for offline pre-roll, but
                // do not allocate Tone, glide or synthesizer voices.
                plan.events.push_back({plan.clock.frame(tick),t,n.pitch,n.id,true});
                plan.events.push_back({plan.clock.frame(tick+length),t,n.pitch,n.id,false});
            });
            continue;
        }
        if(plan.rack.instruments[t].kinu)plan.controls[t]=controls(s,t,plan.clock);
        forEachPlacedNote(s,t,[&](const Note& n,int tick,int length){
            int first=plan.clock.frame(tick),end=plan.clock.frame(tick+length);
            plan.events.push_back({first,t,n.pitch,n.id,true});
            plan.events.push_back({end,t,n.pitch,n.id,false});
            plan.tones.push_back(tone(first,end,t,n.pitch,(plan.gains[t].empty()?track.gain:100)*n.velocity/12700.0));
            plan.tones.back().velocity=n.velocity;
            plan.tones.back().glide=glide(n,tick,length,plan.clock);
        });
    }
    if(routed) {
        // Count actual gated intervals rather than reserving the worst case
        // for every mute key. Blank time never allocates a timeline buffer.
        std::size_t gates=0;
        for(int t=0;t<MaxTracks;++t) {
            const auto& inst=plan.rack.instruments[t];
            if(inst.midiPort && inst.enabled)
                midiGates(s,t,plan.gains[t],[&](const Note&,int,int,int){++gates;});
        }
        devices::MidiSchedule::Records steps;
        steps.reserve(2*gates);
        for(int t=0;t<MaxTracks;++t) {
            const auto& inst=plan.rack.instruments[t];
            if(inst.midiPort && inst.enabled)
                midiGates(s,t,plan.gains[t],[&](const Note& n,int onset,int start,int stop) {
                    const int a=plan.clock.frame(start),b=plan.clock.frame(stop);
                    const int port=inst.midiPort;
                    steps.push_back({{devices::MidiKind::NoteOn,a,port,t,n.id,n.pitch,n.velocity},b,0,onset});
                    steps.push_back({{devices::MidiKind::NoteOff,b,port,t,n.id,n.pitch,0},0,0,onset});
                });
        }
        plan.midi.finish(std::move(steps));
    }
    plan.indexTones();
    std::sort(plan.events.begin(), plan.events.end(), [](const Event& a, const Event& b) {
        return std::tie(a.frame, a.on, a.id) < std::tie(b.frame, b.on, b.id);
    });
    return plan;
}
void Plan::indexTones() {
    // A group can overlap its neighbours and a chord may have been entered
    // backwards. Use a prefix maximum of ends and a suffix minimum of starts
    // to skip the left and right sides safely, without reordering voices.
    size_t i=0;
    for(int t=0;t<MaxTracks;++t) {
        auto& row=index[t];
        row.offset=i;
        while(i<tones.size() && tones[i].track==t)++i;
        row.count=i-row.offset;
        row.groups.clear();
        if(row.count<=TrackIndex::Width)continue;
        row.groups.reserve((row.count+TrackIndex::Width-1)/TrackIndex::Width);
        int through=0;
        for(size_t start=row.offset;start<i;start+=TrackIndex::Width) {
            int from=tones[start].first;
            for(size_t j=start;j<std::min(i,start+TrackIndex::Width);++j) {
                from=std::min(from,tones[j].first);
                through=std::max(through,tones[j].end);
            }
            row.groups.push_back({from,through});
        }
        for(size_t j=row.groups.size()-1;j>0;--j)
            row.groups[j-1].first=std::min(row.groups[j-1].first,row.groups[j].first);
    }
}
std::span<const Tone> Plan::voices(int track,int first,int end) const noexcept {
    const auto& row=index[track];
    if(!row.count || first>=end)return {};
    const auto all=std::span(tones).subspan(row.offset,row.count);
    if(row.groups.empty())return all;
    const auto lo=std::upper_bound(row.groups.begin(),row.groups.end(),first,
        [](int f,const auto& group){return f<group.end;});
    const auto hi=std::lower_bound(lo,row.groups.end(),end,
        [](const auto& group,int f){return group.first<f;});
    if(lo==hi)return {};
    const auto offset=size_t(lo-row.groups.begin())*TrackIndex::Width;
    return all.subspan(offset,std::min(row.count-offset,size_t(hi-lo)*TrackIndex::Width));
}
// Each tone is a closed-form function of its age. Rendering the intersection
// [first,end) cannot accumulate phase drift, even across arbitrary partitions.
static void mix(const Tone& n, int generator, int pos, int count, float* out, int rate, GainCursor gain={},
                const SampleSlot* instrument=nullptr, devices::PanCursor pan={}, float* tap=nullptr) noexcept {
    const int first = std::max(pos, n.first), end = std::min(pos + count, n.end);
    const double inv = 1.0 / rate;
    const Sample* sample=instrument ? instrument->data.get() : nullptr;
    const double ratio=sample?std::exp2((n.pitch-instrument->rootKey)/12.)*sample->rate/rate:1.;
    for (int i = first; i < end; ++i) {
        uint32_t age = uint32_t(i - n.first);
        double t = age * inv, phase = t * n.radians;
        double sampleAge=age;
        double panL=(!sample && generator==2) ? .82f : 1.f;
        double panR=(!sample && generator==1) ? .92f : 1.f;
        if (n.glide) {
            const auto expr=n.glide->position(int(age));
            sampleAge=expr.phase;
            phase=sampleAge*inv*n.radians;
            expr.expression.apply(panL,panR);
        }
        double x=0;
        if(sample) {
            if(sampleAge*ratio>=instrument->frames())break;
        } else if (generator == 0) {
            uint32_t r = age * 0x9e3779b9u;
            r = (r ^ (r >> 16)) * 0x85ebca6bu;
            double noise = double(r >> 8) / 8388608.0 - 1.0;
            if (n.pitch <= 36)
                x = .78 * std::sin(Tau * (50*t + 1.9*(1-std::exp(-53*t)))) * std::exp(-15*t);
            else if (n.pitch <= 40)
                x = (.46*noise + .22*std::sin(Tau*186*t)) * std::exp(-24*t);
            else x = .34 * noise * std::exp(-78*t);
        } else if (generator == 1) {
            x = (.43 * std::sin(phase) + .11 * std::sin(phase*2)) * std::exp(-1.9*t);
        } else {
            x = (.31 * std::sin(phase) + .1 * std::sin(phase*2.002) + .052 * std::sin(phase*3))
                * (.24 + .76*std::exp(-6*t));
        }
        double envelope = std::min({1.0, t * (generator == 0 ? 1500 : 240), (n.end-i)*inv*70});
        pan.advance(i);
        const float left=pan.left,right=pan.right;
        const float scale=gain ? gain.at(i) : 1.f;
        float l,r;
        if(sample){
            float value=scale*float(n.level*std::min(1.,(n.end-i)*inv*200));
            l=instrument->read(sampleAge*ratio,0)*value*float(panL)*left;
            r=instrument->read(sampleAge*ratio,1)*value*float(panR)*right;
        }else{
            float value=float(x*envelope*n.level)*scale;
            l=value*float(panL)*left;
            r=value*float(panR)*right;
        }
        out[2*(i-pos)]+=l;out[2*(i-pos)+1]+=r;
        if(tap){tap[2*(i-pos)]+=l;tap[2*(i-pos)+1]+=r;}
    }
}
// Region timing is independent of instrument note length and gain. Route
// through the same post-fader tap as a sampler before the track's FX.
static void mixRegion(const Plan& p,int t,int first,int count,float* out,float* tap) noexcept {
    const auto& clip=*p.audio[t];
    const auto span=audioRange(clip);
    const int end=std::min(first+count,span.end);
    GainCursor level(p.gains[t],p.clock);
    devices::PanCursor pan(p,t,p.balance[t]);
    constexpr int block=128;
    std::array<float,2*block> pcm;
    for(int at=std::max(first,span.first);at<end;at+=block){
        const int n=std::min(end-at,block);
        readAudio(clip,at,n,pcm.data());
        for(int i=0;i<n;++i){
            const float gain=level ? level.at(at+i) : p.gains[t].base*.01f;
            pan.advance(at+i);
            const float left=pcm[2*i]*gain*pan.left,right=pcm[2*i+1]*gain*pan.right;
            const int j=2*(at+i-first);
            out[j]+=left;out[j+1]+=right;
            if(tap){tap[j]+=left;tap[j+1]+=right;}
        }
    }
}
// Cached worker output is an absolute timeline, not a pitched sample instrument.
static void mixExternal(const Plan& p,int t,int pos,int count,float* out,float* tap) noexcept {
    if(p.usesAy[t]){
        const auto* ay=p.ayAudio[t].get();
        if(!ay || ay->rate!=p.rate || pos>=ay->frames)return;
        const int end=std::min(pos+count,ay->frames);
        auto it=std::lower_bound(ay->chunks.begin(),ay->chunks.end(),pos/AyStem::Block,
                [](const AyStem::Chunk& c,int i){return c.index<i;});
        GainCursor level(p.gains[t],p.clock);
        devices::PanCursor pan(p,t,p.balance[t]);
        for(;it!=ay->chunks.end() && it->index*AyStem::Block<end;++it){
            const int start=it->index*AyStem::Block;
            for(int f=std::max(pos,start);f<std::min(end,start+AyStem::Block);++f){
                const float gain=level ? level.at(f) : p.vstGain[t]*.01f;
                pan.advance(f);
                const float l=pan.left,r=pan.right;
                const float left=it->pcm[2*(f-start)]*gain*l,right=it->pcm[2*(f-start)+1]*gain*r;
                const int i=2*(f-pos);
                out[i]+=left;out[i+1]+=right;
                if(tap){tap[i]+=left;tap[i+1]+=right;}
            }
        }
        return;
    }
    const auto* pcm=p.vstAudio[t].get();if(!pcm)return;
    GainCursor level(p.gains[t],p.clock);
    devices::PanCursor pan(p,t,p.balance[t]);
    const double ratio=double(pcm->rate)/p.rate;
    for(int i=0;i<count;++i){
        const int frame=pos+i;
        const float gain=level ? level.at(frame) : p.vstGain[t]*.01f;
        pan.advance(frame);
        const float l=pan.left,r=pan.right;
        const float left=pcm->at(frame*ratio,0)*gain*l,right=pcm->at(frame*ratio,1)*gain*r;
        out[2*i]+=left;out[2*i+1]+=right;
        if(tap){tap[2*i]+=left;tap[2*i+1]+=right;}
    }
}
void render(const Plan& p, int pos, int frames, float* out, bool loop) noexcept {
    renderBuses(p,pos,frames,out,{},loop);
}
void renderBuses(const Plan& p,int pos,int frames,float* out,std::array<float*,MaxTracks> taps,bool loop) noexcept {
    if(frames<=0)return;
    std::fill_n(out, 2 * frames, 0.f);
    for(auto tap:taps)if(tap)std::fill_n(tap,2*frames,0.f);
    if (pos < 0 || p.frames <= 0) return;
    const auto range=p.range(loop);
    if (loop) pos=range.wrap(pos);
    while (frames > 0 && pos < range.end) {
        int count = std::min(range.end - pos, frames);
        for(int t=0;t<MaxTracks;++t)if(p.active[t])
            for(const auto& n:p.voices(t,pos,pos+count))
                if(n.first<pos+count && n.end>pos)
                    mix(n,p.generator[t],pos,count,out,p.rate,{p.gains[t],p.clock},&p.samples[t],{p,t,p.balance[t]},taps[t]);
        for(int t=0;t<MaxTracks;++t)if(p.audio[t])mixRegion(p,t,pos,count,out,taps[t]);
        for(int t=0;t<MaxTracks;++t)if(p.usesVst[t] || p.usesAy[t])mixExternal(p,t,pos,count,out,taps[t]);
        devices::finishStrip(p,devices::Master,pos,count,out);
        if (!loop) break;
        pos = range.first; out += count * 2; frames -= count;
        for(auto& tap:taps)if(tap)tap+=2*count;
    }
}
void renderTrack(const Plan& p,int track,int pos,int frames,float* out,float* drySum) noexcept {
    if(frames<=0)return;
    std::fill_n(out,2*frames,0.f);
    if(track<0 || track>=MaxTracks || !p.active[track] || pos<0 || pos>=p.frames)return;
    int count=std::min(p.frames-pos,frames);
    if(p.audio[track]){mixRegion(p,track,pos,count,out,drySum);return;}
    if(p.usesVst[track] || p.usesAy[track]){mixExternal(p,track,pos,count,out,drySum);return;}
    for(const auto& n:p.voices(track,pos,pos+count))
        if(n.first<pos+count && n.end>pos)
            mix(n,p.generator[track],pos,count,out,p.rate,{p.gains[track],p.clock},&p.samples[track],{p,track,p.balance[track]},drySum);
}
void audition(const Plan& p,int track,int pitch,int vel,int age,int count,float* stereo) noexcept {
    if(track>=0 && track<MaxTracks && p.active[track] && !p.samples[track].region && !p.usesVst[track] && !p.usesAy[track] && !p.rack.instruments[track].midiPort)
        mix(tone(0,p.rate/5,track,pitch,vel/160.),p.generator[track],age,count,stereo,p.rate,{},&p.samples[track]);
}
void audition(int track, int pitch, int vel, int age, int count, float* stereo) noexcept {
    mix(tone(0, Rate/5, track, pitch, vel/160.0), std::min(track,2), age, count, stereo, Rate);
}
int16_t quantize(float sample) noexcept {
    return int16_t(std::clamp(sample, -1.f, 1.f) * 32767.f);
}
}
