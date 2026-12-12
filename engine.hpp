// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "automation.hpp"
#include "samples.hpp"
#include "meter.hpp"
#include <array>
#include <cstdint>
#include <vector>

namespace ayaori {
constexpr int PPQ = 960, Step = PPQ / 4, ClipTicks = 16 * PPQ, SongTicks = 2 * ClipTicks;
constexpr int Rate = 48000, MaxNotes = 256;
struct Note {
    int id, tick, length, pitch, velocity;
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
struct Track {
    int gain = 76;
    bool mute = false;
    std::array<Clip, 2> clips;
    SampleSlot sample;
    int balance=50; // 0 hard left, 50 unchanged, 100 hard right
    bool operator==(const Track&) const = default;
};
// The first schema has fixed track IDs, instruments and placements: drums, bass,
// lead. Each of the two clip slots is an independent four-bar placement.
struct Song {
    int bpm = 120, nextId = 1;
    Meter meter;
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
struct Tone {
    int first, end, track, pitch;
    double level, radians;
};
struct Plan {
    int rate, frames;
    std::vector<Event> events;
    std::vector<Tone> tones;
    ClockMap clock;
    std::array<GainMap,3> gains;
    std::array<SampleSlot,3> samples;
    std::array<int,3> balance{50,50,50};
    int master=100;
};
int frameAt(int tick, int bpm, int rate);
Plan compile(const Song&, int rate = Rate);
// Independent absolute-position rendering; no residual voices after seek/stop.
// The caller supplies 2 * frames interleaved floats, and owns the immutable plan.
void render(const Plan&, int position, int frames, float* stereo, bool loop = false) noexcept;
void renderTrack(const Plan&, int track, int position, int frames, float* stereo) noexcept;
void audition(const Plan&, int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
void audition(int track, int pitch, int velocity, int age, int frames, float* stereo) noexcept;
int16_t quantize(float sample) noexcept;
}
