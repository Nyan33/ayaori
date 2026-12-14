// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <memory>
#include <span>
#include <vector>

namespace ayaori { struct Plan; }

namespace ayaori::devices {
// Internal control ports. Not an OS MIDI device, audio bus or SMF channel.
inline constexpr int MaxMidiPort = 256;
inline constexpr int MidiBlockFrames = 256;
enum class MidiKind { Panic, NoteOff, NoteOn };
struct MidiEvent {
    MidiKind kind{};
    int offset{},port{},track=-1,id{},pitch{},velocity{};
    bool operator==(const MidiEvent&) const = default;
};

// Control-thread schedule. A note id is stable across passes; the time is
// an absolute frame here and becomes block-relative only at dispatch.
struct MidiSchedule {
    struct Stamp {
        MidiEvent message;
        int end{},through{},onset{}; // release, prefix maximum, original attack tick
    };
    // Frozen once on the control thread. A prepared player can retain
    // the same storage across Plan copies/moves without a borrowed pointer.
    using Records=std::vector<Stamp>;
    std::shared_ptr<const Records> records;
    int peak{};
    std::span<const Stamp> steps() const noexcept {
        return records ? std::span<const Stamp>(*records) : std::span<const Stamp>{};
    }
    void finish(Records steps);
};

// A single-owner view into this processing quantum, shared by serial inserts.
// Scratch is allocated only at preparation. events() is valid until the next
// query; consume the span immediately and never retain its address in a DSP.
class MidiBlock {
    const Plan* source{};
    int first{},count{},history{};
    bool looping{},chase{};
    mutable std::vector<MidiEvent> scratch;
public:
    explicit MidiBlock(const Plan&);
    void begin(const Plan&,int position,int frames,bool loop,int previousFrames,bool resync) noexcept;
    std::span<const MidiEvent> events(int port,int upstreamDelayFrames=0) const noexcept;
    int position(int upstreamDelayFrames,int offset=0) const noexcept;
    int contiguous(int upstreamDelayFrames,int offset=0) const noexcept;
};
} // namespace ayaori::devices
