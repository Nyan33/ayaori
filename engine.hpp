// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "project_storage.hpp"
#include "automation.hpp"
#include "audio_clip.hpp"
#include "project_info.hpp"
#include "samples.hpp"
#include "meter.hpp"
#include "ay_instrument.hpp"
#include "src/devices/state.hpp"
#include "src/devices/external_effect.hpp"
#include <algorithm>
#include <memory>
#include <optional>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace ayaori {
constexpr int Rate = 48000, LegacyMaxNotes=256, MaxNotes=4096, MaxSlides=64, NoteGroups=16;
#define AYAORI_HAS_NOTE_SLIDES 1
#define AYAORI_HAS_SLIDE_EXPRESSION 1
struct SlideCapabilities {
    bool pitch{}, fine{}, pan{}, volume{};
};
struct Slide {
    // Relative ticks. A pitch of -1 leaves the last absolute MIDI key
    // unchanged. Omitted targets inherit; explicit zero is a valid target.
    int offset, length, pitch;
    std::optional<int> fine{}, pan{}, volume{}; // cents, -100..100, 0..127
    bool operator==(const Slide&) const = default;
};
struct Note {
    int id, tick, length, pitch, velocity;
    std::vector<Slide> slides{};
    int fine = 0, pan = 0; // Initial cents and stereo balance. Volume starts at velocity.
    int colorGroup=0; // 0..15, independent of MIDI channels
    bool slideNote=false; // silent target; velocity becomes target level
    bool operator==(const Note&) const = default;
};
struct Clip {
    int id = 0;
    std::vector<Note> notes;
    int pattern=0; // 0: standalone, otherwise a source ID shared by linked placements
    int sourceId() const noexcept {return pattern?pattern:id;}
    bool operator==(const Clip&) const = default;
};
struct RetainedPattern {
    Clip clip;
    int source=ClipTicks;
    bool operator==(const RetainedPattern&) const=default;
};
struct Placement {
    int source=ClipTicks; // source loop end in clip-local ticks
    int length=ClipTicks; // duration on the arrangement
    int first=-1; // absolute onset; -1 retains the original A/B origin
    int start(int slot) const noexcept { return first<0 ? slot*ClipTicks : first; }
    bool operator==(const Placement&) const=default;
    bool valid(int slot) const {
        return slot>=0 && slot<2 && (first==-1 || (first>=0 && first%Step==0 && first<MaxSongTicks)) &&
               source>=Step && source<=MaxSongTicks && source%Step==0 &&
               length>=Step && length<=MaxSongTicks-start(slot) && length%Step==0;
    }
};
struct Track {
    int gain = 76;
    bool mute = false;
    std::array<Clip, 2> clips;
    std::array<Placement,2> placements{};
    int start(int slot) const noexcept { return placements[slot].start(slot); }
    int end(int slot) const noexcept { return start(slot)+placements[slot].length; }
    bool originalLayout() const noexcept { return start(0)==0 && start(1)==ClipTicks; }
    int visibleStart(int slot) const noexcept {
        return slot==1 && originalLayout() ? std::max(start(1),end(0)) : start(slot);
    }
    bool validPlacements() const noexcept {
        if(!placements[0].valid(0) || !placements[1].valid(1))return false;
        // A may cover B in the original layout without changing B's phase.
        // Empty source slots are editor affordances, not occupied time.
        return originalLayout() || clips[0].notes.empty() || clips[1].notes.empty() ||
               end(0)<=start(1) || end(1)<=start(0);
    }
    SampleSlot sample;
    // Layer zero uses the original v17 sample/region. Additional clips on
    // this same strip do not steal a track, a mixer slot or a routing edge.
    std::vector<SampleSlot> extraAudio;
    bool emptyAudio=false; // last region removed, channel and inserts retained
    bool isAudio() const noexcept {return emptyAudio || sample.region.has_value();}
    int audioCount() const noexcept {return sample.region?1+int(extraAudio.size()):0;}
    const SampleSlot& audioAt(int i) const {return i?extraAudio.at(i-1):sample;}
    SampleSlot& audioAt(int i) {return i?extraAudio.at(i-1):sample;}
    int balance=50; // 0 hard left, 50 unchanged, 100 hard right
    AySource ay;
    ExternalInstrument external;
    VstInsert externalFx;
    // Wire versions 1–9 always had every bus in use. New desktop sessions
    // reserve the storage but do not expose a track until a source is chosen.
    bool active=false;
    int generator=-1; // auto, or 0: Drums / 1: Bass / 2: Lead
    int source(int index) const noexcept { return generator>=0 ? generator : std::min(index,2); }
    std::string name; // Optional UTF-8 track label, never a plug-in file path.
    bool operator==(const Track&) const = default;
};
struct Cycle {
    int first=0, end=0; // 0,0 is the automatic whole-arrangement loop, not an explicit span.
    bool valid() const {
        return first>=0 && first<end && end<=MaxSongTicks && first%Step==0 && end%Step==0;
    }
    bool operator==(const Cycle&) const=default;
};
// The first schema has fixed track IDs, instruments and placements: drums, bass,
// lead. Each of the two clip slots is an independent four-bar placement.
struct Song {
    int bpm = 120, nextId = 1;
    ProjectInfo info;
    ProjectStorage storage;
    Meter meter;
    devices::State rack;
    int master=100;
    std::array<Track, devices::Master> tracks;
    int minimumTicks=SongTicks; // 0 follows content; never truncate a placement or automation.
    Cycle cycle;
    // Legacy files infer activation from the range. Store a departure from that default
    // separately so old projects keep their exact encoding and selection geometry.
    bool overrideLoopDefault=false;
    bool loopEnabled() const { return (cycle!=Cycle{})!=overrideLoopDefault; }
    void setLoopEnabled(bool on){ overrideLoopDefault=(cycle!=Cycle{})!=on; }
    int contentTicks() const;
    int endTick() const;
    Cycle loopRange() const { return cycle==Cycle{} ? Cycle{0,endTick()} : cycle; }
    int scaleRoot=0,scaleMode=0;
    bool scaleSnap=false;
    bool autoCrossfade=false;
    std::vector<Automation> automation;
    std::vector<RetainedPattern> retainedPatterns;
    std::vector<Automation> retainedAutomation;
    std::vector<SampleSlot> retainedAudio;
    const Automation* find(Target) const;
    const Automation* clipById(int id) const;
    std::optional<Automation> envelope(Target,int horizon=0) const;
    std::optional<ControlInfo> control(ControlKey) const;
    bool attached(const Automation&) const;
    bool validControl(const Automation&) const;
    void orphanMissing(const Song& before);
    void orphanOwner(int bus,DeviceKind device={});
    void orphanSource(int track);
    void orphanLegacy(int track,bool synthOnly=false);
    int placeControl(ControlKey,const ControlInfo&,int first,int end,int lane=-1,
                     ControlSeed seed=ControlSeed::Held);
    int baseValue(Target) const;
    int value(Target,int tick) const;
    bool create(Target);
    int place(Target,int first,int end,int lane);
    bool accepts(const Automation& proposal) const;
    int freeTrack() const noexcept;
    int trackCount() const noexcept {
        return int(std::count_if(tracks.begin(),tracks.end(),[](const Track& t){return t.active;}));
    }
    bool activate(int target);
    bool removeTrack(int target);
    static Song blank(int bpm=120);
    Song();
    void duplicate(int track, int from);
    bool withinRenderBudget() const noexcept;
    bool valid() const;
    bool operator==(const Song&) const = default;
};
// A owns its visible overlap with B. Neither B's data nor its clock move;
// shortening A reveals the unmodified B again. Preserve source IDs on every
// repeat. Only the immutable render plan expands events, never the Song.
// A viewport filters intersecting attacks/sustains, without moving or cutting
// their actual bounds. Every note ends by its own source-repeat boundary.
// A transient edit can share the arrangement's repeat/trim geometry without
// copying the track or publishing the in-progress notes to the audio thread.
template<class Visitor> void forEachClipNote(const Track& track,int slot,const Clip& source,
                                              Visitor&& visit,int from,int to){
    const auto& p=track.placements[slot];
    if(source.notes.empty() || !p.valid(slot))return;
    const int first=track.visibleStart(slot),end=track.end(slot);
    const int lo=std::max(first,from),hi=std::min(end,to);
    if(lo>=hi)return;
    const int start=track.start(slot);
    for(int origin=start+(lo-start)/p.source*p.source;origin<hi;origin+=p.source){
        int limit=std::min(end,origin+p.source);
        for(const auto& note:source.notes){
            int tick=origin+note.tick;
            if(tick<first || tick>=limit || tick>=hi)continue;
            const int length=std::min(note.length,limit-tick);
            if(tick+length>lo)visit(note,tick,length);
        }
    }
}
template<class Visitor> void forEachClipNote(const Track& track,int slot,Visitor&& visit,
                                              int from=0,int to=MaxSongTicks){
    forEachClipNote(track,slot,track.clips[slot],visit,from,to);
}
// Visitors must consume notes during the call. A projected clip is temporary;
// no materialized note array is kept in Song, Plan or the audio callback.
Clip soundingClip(const Track&,int slot,int prefix);
const char* noteGroupError(const Song&) noexcept;
template<class Visitor> void forEachPlacedNote(const Song& s,int track,Visitor&& visit,
                                               int from=0,int to=MaxSongTicks){
    const auto& row=s.tracks[track];
    const int earlier=row.start(1)<row.start(0);
    auto play=[&](int slot){
        const auto& p=row.placements[slot];
        const auto& clip=row.clips[slot];
        if(!p.valid(slot) || clip.notes.empty())return;
        const int start=row.start(slot),first=row.visibleStart(slot),end=row.end(slot);
        if(first>=end || from>=end || to<=first)return;
        if(std::none_of(clip.notes.begin(),clip.notes.end(),[](const auto& n){return n.slideNote;})){
            forEachClipNote(row,slot,clip,visit,from,to);
            return;
        }
        const int prefix=(first-start)%p.source;
        const int full=prefix?first+p.source-prefix:first;
        if(prefix && from<full){
            auto tail=soundingClip(row,slot,prefix);
            forEachClipNote(row,slot,tail,visit,from,std::min(full,to));
        }
        if(full<end && full<to){
            auto pass=soundingClip(row,slot,0);
            forEachClipNote(row,slot,pass,visit,std::max(from,full),to);
        }
    };
    play(earlier);play(1-earlier);
}
SlideCapabilities slideCapabilities(const Song&,int track) noexcept;
bool supportsSlides(const Song&,int track) noexcept;
Song demo();
struct History {
    Song song;
    bool commit(const Song& before);
    bool canUndo() const{return !past.empty();}
    bool canRedo() const{return !future.empty();}
    bool undo();
    bool redo();
private:
    std::vector<Song> past, future;
};
struct Event {
    int frame, track, pitch, id;
    bool on;
};
// Analytic integral of an exponential frequency ramp. The age is local
// to one held note, never a bend shared with another voice.
struct PitchCurve {
    struct Expression {
        double volume = 1, pan = 0;
        // Interpolate toward the requested side, retaining the original
        // stereo image at centre and never boosting either channel.
        void apply(double& left, double& right) const noexcept;
    };
    struct Position { double phase; Expression expression; };
    struct Segment {
        int first, end;
        double phase, ratio, slope, phaseEnd, ratioEnd;
        Expression startMix, endMix;
        double at(int age) const noexcept;
    };
    std::vector<Segment> segments;
    double initialRatio = 1;
    Expression initialMix;
    Position position(int age) const noexcept;
    double at(int age) const noexcept;
};
struct Tone {
    int first, end, track, pitch;
    double level, radians;
    int velocity = 127;
    std::shared_ptr<const PitchCurve> glide{};
};
using AyAudio=std::array<std::shared_ptr<const AyStem>,MaxTracks>;
struct Plan {
    int rate, frames;
    int endTick=SongTicks; // non-loop playback and whole-song export endpoint
    int cycleFirst=0, cycleEnd=0; // absolute sample frames; zero end = whole song
    struct Range {
        int first,end;
        int wrap(int64_t position) const noexcept {
            if (position<first || end<=first) return first;
            return first+int((position-first)%(end-first));
        }
    };
    Range range(bool loop) const noexcept {
        if (loop && cycleFirst>=0 && cycleEnd>cycleFirst && cycleEnd<=clock.frame(clock.endTick))
            return {cycleFirst,cycleEnd};
        return {0,frames};
    }
    std::vector<Event> events;
    devices::MidiSchedule midi;
    std::vector<Tone> tones;
    // Keep source summation order (notes need not be sorted within a pattern).
    // Only the occupied groups of long tracks need a frame index.
    struct TrackIndex {
        static constexpr std::size_t Width=32;
        struct Limits { int first,end; };
        std::size_t offset=0,count=0;
        std::vector<Limits> groups;
    };
    std::array<TrackIndex,MaxTracks> index;
    void indexTones(); // control thread, after finalizing the grouped tone list
    std::span<const Tone> voices(int track,int first,int end) const noexcept;
    ClockMap clock;
    std::array<bool,MaxTracks> active{};
    std::array<int,MaxTracks> generator{};
    ControlBanks motion;
    std::array<GainMap,MaxTracks> gains;
    std::array<KinuControls,MaxTracks> controls;
    std::array<SampleSlot,MaxTracks> samples;
    std::array<AudioPlaybackPtr,MaxTracks> audio{};
    devices::State rack;
    devices::ExternalEffectFactory externalEffects; // approved binaries, installed by desktop
    std::array<int,MaxTracks> balance{};
    int master=100;
    std::array<bool,MaxTracks> usesAy{};
    AyAudio ayAudio{};
    std::array<bool,MaxTracks> usesVst{};
    std::array<int,MaxTracks> vstGain{};
    std::array<SamplePtr,MaxTracks> vstAudio{};
    std::array<SamplePtr,MaxTracks> vstWet{};
    std::array<int,MaxTracks> vstMix{};
};
using ExternalAudio=std::array<SamplePtr,MaxTracks>;
int frameAt(int tick, int bpm, int rate);
Plan compile(const Song&, int rate = Rate, int minimumTicks=0);
// Independent absolute-position rendering; no residual voices after seek/stop.
// The caller supplies 2 * frames interleaved floats, and owns the immutable plan.
void render(const Plan&, int position, int frames, float* stereo, bool loop = false) noexcept;
// Optional caller-owned stereo bus buffers expose the exact samples summed
// for playback. No second synth pass; null taps cost no buffer space.
#define AYAORI_HAS_RENDER_BUSES 1
void renderBuses(const Plan&,int position,int frames,float* stereo,std::array<float*,MaxTracks> taps,bool loop=false) noexcept;
// Stateless instrument feeds only. Use devices::Player for post-FX audio.
void renderTrack(const Plan&, int track, int position, int frames, float* stereo,
                 float* drySum=nullptr) noexcept;
void audition(const Plan&, int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
void audition(int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
int16_t quantize(float sample) noexcept;
}
