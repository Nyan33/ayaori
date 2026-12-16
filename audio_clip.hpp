// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "automation.hpp"
#include "samples.hpp"
#include <optional>
#include <string>

namespace ayaori {
// Each clip owns a reference to an immutable recording. A region is a scheduled audio
// source, NOT a note held on the root key. A derived sampler has the same
// recording and optional cut, never the region's pitch/time treatment.
enum class AudioMode { Stretch, Resample, Vocal };
enum class AudioFit { Original, SourceBpm, Beats, Seconds };
// Bound simultaneous DSP, not the length of a performance. A lane can
// use the full playlist budget when clips do not all sound at once.
inline constexpr int MaxLaneVoices=16, MaxAudioClips=MaxPlaylistClips;
inline constexpr int FadeRate=48000, MaxFade=MaxSongTicks/PPQ*FadeRate;
struct AudioFade {
    // -1 follows the project. Zero deliberately pins a silent-length fade,
    // so moving an overlap cannot replace a carefully chosen hard cut.
    int duration=-1; // 48 kHz reference frames, never source PCM positions
    int tension=0;   // -100…+100; 0 = linear, or symmetric for smooth
    bool smooth=false;
    bool valid() const noexcept {
        return duration>=-1 && duration<=MaxFade && tension>=-100 && tension<=100;
    }
    bool operator==(const AudioFade&) const=default;
};
struct AudioRegion {
    int tick=0;
    AudioMode mode=AudioMode::Stretch;
    int cents=0;
    AudioFit fit=AudioFit::Original;
    int amount=0; // 0, BPM * 100, PPQ ticks or milliseconds, respectively
    int repeats=1;
    int formant=0; // Vocal only: cents of resonance shift relative to the take
    std::array<AudioFade,2> fades{}; // in, out
    std::string label; // optional UTF-8 clip name, not a local path
    bool operator==(const AudioRegion&) const=default;
};
struct SampleSlot {
    SamplePtr data;
    int rootKey=60;
    int first=0, last=0; // half-open source frame positions; 0 end = to EOF
    std::optional<AudioRegion> region{};
    int end() const noexcept {return last?last:data?data->frames():0;}
    int frames() const noexcept {return end()-first;}
    bool valid() const noexcept;
    // A cut must not interpolate a sample from outside its right edge.
    float read(double frame,int channel) const noexcept {
        if(!(frame>=0 && frame<frames()))return 0;
        if(!last || frame<frames()-1)return data->at(first+frame,channel);
        return data->at(last-1,channel)*float(frames()-frame);
    }
    SampleSlot sampler(bool whole=false) const {
        return {data,rootKey,whole?0:first,whole?0:last};
    }
    bool operator==(const SampleSlot& other) const {
        if(rootKey!=other.rootKey || first!=other.first || last!=other.last || region!=other.region)return false;
        if(data==other.data)return true;
        if(!data || !other.data)return false;
        // A source replacement is an undoable edit even when the two WAVs
        // decode to the same PCM. Old embedded projects have no provenance.
        const auto& a=data->source;
        const auto& b=other.data->source;
        if(!a.identity.empty() && !b.identity.empty() &&
           (a.identity!=b.identity || a.sha256!=b.sha256))return false;
        return *data==*other.data;
    }
};
// Musical fits anchor each loop to the absolute tempo map. Fixed-time clips
// and unknown-tempo recordings retain seconds even across tempo changes.
struct AudioSpan {
    int first=0,end=0,firstTick=0,endTick=0;
    int ticks=0; // per loop; 0 for fixed-time
    double period=0; // unrounded output frames per fixed-time loop
    bool valid() const noexcept {return end>first;}
    int boundary(const ClockMap&,int repeat) const noexcept;
};
AudioSpan audioSpan(const SampleSlot&,const ClockMap&) noexcept;
int audioHorizon(const Song&); // -1 if a region exceeds the song limit
// Constructed off the audio thread. No callback allocates, seeks a decoder
// or consults the editable session.
struct Track;
class AudioPlayback;
using AudioPlaybackPtr=std::shared_ptr<const AudioPlayback>;
AudioPlaybackPtr prepareAudio(const SampleSlot&,const ClockMap&);
AudioPlaybackPtr prepareLane(const Track&,const ClockMap&,bool automatic);
AudioSpan audioRange(const AudioPlayback&) noexcept;
void readAudio(const AudioPlayback&,int frame,int count,float* stereo) noexcept;
}
