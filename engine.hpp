// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "automation.hpp"
#include "samples.hpp"
#include "meter.hpp"
#include "vst_binding.hpp"
#include "src/devices/state.hpp"
#include <memory>
#include <optional>
#include <array>
#include <cstdint>
#include <vector>

namespace ayaori {
constexpr int PPQ = 960, Step = PPQ / 4, ClipTicks = 16 * PPQ, SongTicks = 2 * ClipTicks;
constexpr int Rate = 48000, MaxNotes = 256;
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
    bool operator==(const Note&) const = default;
};
struct Clip {
    int id = 0;
    std::vector<Note> notes;
    bool operator==(const Clip&) const = default;
};
struct SampleSlot {
    SamplePtr data;
    int rootKey=60;
    bool valid() const {
        return data ? data->valid() && rootKey>=24 && rootKey<=95 : rootKey==60;
    }
    bool operator==(const SampleSlot& other) const {
        return rootKey==other.rootKey && (data==other.data || (data && other.data && *data==*other.data));
    }
};
struct Placement {
    int source=ClipTicks; // source loop end in clip-local ticks
    int length=ClipTicks; // duration on the arrangement
    bool operator==(const Placement&) const=default;
    bool valid(int slot) const {
        return source>=Step && source<=ClipTicks && source%Step==0 &&
               length>=Step && length<=SongTicks-slot*ClipTicks && length%Step==0;
    }
};
struct Track {
    int gain = 76;
    bool mute = false;
    std::array<Clip, 2> clips;
    std::array<Placement,2> placements{};
    int visibleStart(int slot) const{return slot==0?0:std::max(ClipTicks,placements[0].length);}
    int end(int slot) const{return slot*ClipTicks+placements[slot].length;}
    SampleSlot sample;
    int balance=50; // 0 hard left, 50 unchanged, 100 hard right
    ExternalInstrument external;
    VstInsert externalFx;
    bool operator==(const Track&) const = default;
};
// The first schema has fixed track IDs, instruments and placements: drums, bass,
// lead. Each of the two clip slots is an independent four-bar placement.
struct Song {
    int bpm = 120, nextId = 1;
    Meter meter;
    devices::State rack;
    int master=100;
    std::array<Track, 3> tracks;
    std::vector<Automation> automation;
    const Automation* find(Target) const;
    int value(Target,int tick) const;
    bool create(Target);
    Song();
    void duplicate(int track, int from);
    bool valid() const;
    bool operator==(const Song&) const = default;
};
// A owns its visible overlap with B. Neither B's data nor its clock move;
// shortening A reveals the unmodified B again. Preserve source IDs on every
// repeat. Only the immutable render plan expands events, never the Song.
template<class Visitor> void forEachClipNote(const Track& track,int slot,Visitor&& visit){
    const auto& p=track.placements[slot];
    const int first=track.visibleStart(slot),end=track.end(slot);
    for(int origin=slot*ClipTicks;origin<end;origin+=p.source){
        int limit=std::min(end,origin+p.source);
        for(const auto& note:track.clips[slot].notes){
            int tick=origin+note.tick;
            if(tick>=first && tick<limit)visit(note,tick,std::min(note.length,limit-tick));
        }
    }
}
template<class Visitor> void forEachPlacedNote(const Song& s,int track,Visitor&& visit){
    for(int slot=0;slot<2;++slot)forEachClipNote(s.tracks[track],slot,visit);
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
struct Plan {
    int rate, frames;
    std::vector<Event> events;
    std::vector<Tone> tones;
    ClockMap clock;
    std::array<GainMap,3> gains;
    std::array<KinuControls,3> controls;
    std::array<SampleSlot,3> samples;
    devices::State rack;
    std::array<int,3> balance{50,50,50};
    int master=100;
    std::array<bool,3> usesVst{};
    std::array<int,3> vstGain{};
    std::array<SamplePtr,3> vstAudio{};
    std::array<SamplePtr,3> vstWet{};
    std::array<int,3> vstMix{};
};
using ExternalAudio=std::array<SamplePtr,3>;
int frameAt(int tick, int bpm, int rate);
Plan compile(const Song&, int rate = Rate);
// Independent absolute-position rendering; no residual voices after seek/stop.
// The caller supplies 2 * frames interleaved floats, and owns the immutable plan.
void render(const Plan&, int position, int frames, float* stereo, bool loop = false) noexcept;
// Optional caller-owned stereo bus buffers expose the exact samples summed
// for playback. No second synth pass; null taps cost no buffer space.
#define AYAORI_HAS_RENDER_BUSES 1
void renderBuses(const Plan&,int position,int frames,float* stereo,std::array<float*,3> taps,bool loop=false) noexcept;
// Stateless instrument feeds only. Use devices::Player for post-FX audio.
void renderTrack(const Plan&, int track, int position, int frames, float* stereo,
                 float* drySum=nullptr) noexcept;
void audition(const Plan&, int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
void audition(int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
int16_t quantize(float sample) noexcept;
}
