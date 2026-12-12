// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "automation.hpp"
#include "src/devices/state.hpp"
#include <array>
#include <memory>
#include <optional>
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
struct Track {
    int gain = 76;
    bool mute = false;
    std::array<Clip, 2> clips;
    bool operator==(const Track&) const = default;
};
// The first schema has fixed track IDs, instruments and placements: drums, bass,
// lead. Each of the two clip slots is an independent four-bar placement.
struct Song {
    int bpm = 120, nextId = 1;
    std::array<Track, 3> tracks;
    std::vector<Automation> automation;
    devices::State rack;
    const Automation* find(Target) const;
    int value(Target,int tick) const;
    bool create(Target);
    Song();
    void duplicate(int track, int from);
    bool valid() const;
    bool operator==(const Song&) const = default;
};
Song demo();
SlideCapabilities slideCapabilities(const Song&, int track) noexcept;
bool supportsSlides(const Song&, int track) noexcept;
struct History {
    Song song;
    bool commit(const Song& before);
    bool undo();
    bool redo();
    bool canUndo() const noexcept { return !past.empty(); }
    bool canRedo() const noexcept { return !future.empty(); }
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
    devices::State rack;
};
int frameAt(int tick, int bpm, int rate);
Plan compile(const Song&, int rate = Rate);
// Independent absolute-position rendering; no residual voices after seek/stop.
// The caller supplies 2 * frames interleaved floats, and owns the immutable plan.
void render(const Plan&, int position, int frames, float* stereo, bool loop = false) noexcept;
// Render a single dry stereo bus. Out-of-range positions and tracks are silent.
// Optional dry sum preserves the legacy order of note additions without
// synthesizing every voice a second time just to measure separate bus peaks.
void renderTrack(const Plan&, int track, int position, int frames, float* stereo,
                 float* sum = nullptr) noexcept;
void audition(int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
int16_t quantize(float sample) noexcept;
}
