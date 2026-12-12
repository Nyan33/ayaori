// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstnoteexpression.h"
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#endif

namespace ayaori::probe {
using namespace Steinberg;
using namespace Steinberg::Vst;
enum class Instrument { NoteExpressionSynth, Dexed };
constexpr int rate = 48000, block = 256, batch = 4096;
constexpr ParamID noiseVolume = 1, bypassSNA = 5; // Pinned Note Expression Synth only.
static_assert(std::atomic<int>::is_always_lock_free);

inline void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

inline void binaryPipes() {
#ifdef _WIN32
    require(_setmode(_fileno(stdin),_O_BINARY)>=0 && _setmode(_fileno(stdout),_O_BINARY)>=0,
            "binary mode");
#endif
}

// One discrete parameter, not a general automation queue. A completed
// gesture published by the main thread is consumed at the next pull.
struct Transport {
    std::atomic<int> value{0};
    std::atomic<int> completed{0};
    std::atomic<bool> recallRequested{false};
};

// The caller owns initialization, termination and lifetime of the component.
// configure/deactivate on the main thread, serve on the worker thread.
// No instrument, note sequencer or recording lives in this host.
class LiveBus {
    IComponent& component;
    const Instrument instrument;
    const ParamID editTarget;
    const bool recallOnly;
    FUnknownPtr<IAudioProcessor> processor;
    bool active = false;
    EventList events{4};
    ParameterChanges changes{2};
    std::array<float,block> left{},right{};
    float* channels[2]{left.data(),right.data()};
    AudioBusBuffers output{};
    ProcessData data{};
    std::array<int16_t,batch*2> pcm{};
    int calls = 0, total = 0, key = 0, id = 0, applied = 0;

    void parameter(ParamID param, double value) {
        require(!recallOnly,"parameter injection during state recall");
        int32 index = 0;
        auto* queue = changes.addParameterData(param,index);
        require(queue && queue->addPoint(0,value,index)==kResultOk,"input parameter");
    }
    // Only the paired editor test uses chords. In Dexed 1.1.1 the
    // lower held pitch wins in Mono Mode. Neither the command nor the
    // note pair changes between the two attacks, only the real control.
    void chord(int command) {
        const bool start=command=='N';
        require((start || command=='-') && start==(key==0),"unpaired chord");
        key=start?60:0;
        if(start) id+=2;
        for(int i=0;i<2;++i) {
            Event e{};
            if(start) {
                e.type=Event::kNoteOnEvent;
                e.noteOn.noteId=id-1+i;
                e.noteOn.pitch=int16(i?67:60);
                e.noteOn.velocity=.9f;
            } else {
                // Release the upper note first (avoid a mono retrigger).
                e.type=Event::kNoteOffEvent;
                e.noteOff.noteId=id-i;
                e.noteOff.pitch=int16(i?60:67);
            }
            require(events.addEvent(e)==kResultOk,"add chord voice");
            ++total;
        }
    }
    void event(int command) {
        Event e{};
        if (command=='-') {
            require(key!=0,"unmatched release");
            e.type = Event::kNoteOffEvent;
            e.noteOff.noteId = id;
            e.noteOff.pitch = int16(key);
            key = 0;
        } else {
            require(key==0,"overlap");
            key = command=='C' ? 60 : 67;
            e.type = Event::kNoteOnEvent;
            e.noteOn.noteId = ++id;
            e.noteOn.pitch = int16(key);
            e.noteOn.velocity = .9f;
        }
        require(events.addEvent(e)==kResultOk,"add note");
        ++total;
        if (command=='N') {
            // Always the same G4 and -7 semitones of tuning. The ONLY
            // difference on the second note is the editor's bypass value.
            Event expression{};
            expression.type = Event::kNoteExpressionValueEvent;
            expression.noteExpressionValue.noteId = id;
            expression.noteExpressionValue.typeId = kTuningTypeID;
            expression.noteExpressionValue.value = .5 - 7./240.;
            require(events.addEvent(expression)==kResultOk,"add expression");
            ++total;
        }
    }
    void render(int command, int requested, bool paired) {
        for (int start=0; start<batch; start+=block) {
            left.fill(0);
            right.fill(0);
            events.clear();
            changes.clearQueue();
            output.silenceFlags = 0;
            if (!recallOnly && !calls && instrument==Instrument::NoteExpressionSynth) parameter(noiseVolume,0.);
            if (requested!=applied) {
                parameter(editTarget,double(requested));
                applied = requested;
            }
            data.inputParameterChanges = changes.getParameterCount() ? &changes : nullptr;
            if (!start && command!='.') {
                if (paired) chord(command);
                else event(command);
            }
            require(processor->process(data)==kResultOk,"process");
            ++calls;
            int at = start*2;
            for (int i=0; i<block; ++i) for (float* channel : channels) {
                const float sample = channel[i];
                require(std::isfinite(sample) && std::abs(sample)<=1.f,"nonfinite or clipped output");
                pcm[at++] = int16_t(std::lround(sample*32767.f));
            }
        }
    }
public:
    explicit LiveBus(IComponent& c, Instrument kind=Instrument::NoteExpressionSynth,
                     ParamID edit=kNoParamId,bool recalled=false)
        : component(c),instrument(kind),editTarget(edit),recallOnly(recalled),processor(&c) {}
    LiveBus(const LiveBus&) = delete;
    LiveBus& operator=(const LiveBus&) = delete;
    ~LiveBus() {
        if (active) component.setActive(false);
    }
    void configure() {
        require(processor!=nullptr,"no IAudioProcessor");
        require(component.getBusCount(kAudio,kInput)==0 &&
                component.getBusCount(kAudio,kOutput)==1 &&
                component.getBusCount(kEvent,kInput)>=1,"unexpected buses");
        SpeakerArrangement layout=SpeakerArr::kStereo;
        require(processor->setBusArrangements(nullptr,0,&layout,1)==kResultOk,"stereo arrangement");
        require(processor->canProcessSampleSize(kSample32)==kResultTrue,"float32 processing unsupported");
        ProcessSetup setup{kRealtime,kSample32,block,double(rate)};
        require(processor->setupProcessing(setup)==kResultOk,"setupProcessing");
        require(component.activateBus(kAudio,kOutput,0,true)==kResultOk &&
                component.activateBus(kEvent,kInput,0,true)==kResultOk,"activateBus");
        require(component.setActive(true)==kResultOk,"setActive");
        active = true;
        output.numChannels = 2;
        output.channelBuffers32 = channels;
        data.processMode = kRealtime;
        data.symbolicSampleSize = kSample32;
        data.numOutputs = 1;
        data.outputs = &output;
        data.inputEvents = &events;
        data.numSamples = block;
        std::cerr << (recallOnly?"RECALL_CONFIGURED ":"IAudioProcessor ready, realtime F32 stereo ") << rate
                  << " Hz, " << block << " frames\n";
    }
    // Blocking transport is outside render(), not a device callback. An
    // immutable request/response pair bounds the amount of outstanding PCM.
    void serve(Transport* editor=nullptr, std::FILE* replies=stdout) {
        require(active,"inactive component");
        require(!editor || editTarget!=kNoParamId,"missing editor parameter");
        require(!recallOnly || editor,"state recall requires paired input");
        const bool paired=editor && instrument==Instrument::Dexed;
        auto result = processor->setProcessing(true);
        require(result==kResultOk || result==kNotImplemented,"setProcessing");
        struct Stop {
            IAudioProcessor* processor;
            ~Stop() { processor->setProcessing(false); }
        } stop{processor.getInterface()};
        require(std::fputs(recallOnly?"AYARCL01":editor?"AYAEDIT1":"AYALIVE1",replies)>=0 && std::fflush(replies)==0,
                "worker header");
        for (int seq=0; seq<(editor?4096:256); ++seq) {
            int command = std::fgetc(stdin);
            // Optional extension: 'r' ends the original stream AND asks for
            // an independent pass through a newly restored instance. Plain
            // 'q' still closes exactly as it did with the original protocol.
            if (command=='q' || (command=='r' && editor && !recallOnly)) {
                require(key==0,"note left held");
                if(command=='r') editor->recallRequested.store(true);
                std::cerr << (recallOnly?"RECALL_END batches=":"STREAM_END batches=") << seq << " process=" << calls
                          << " events=" << total << '\n';
                return;
            }
            require(command=='.' || command=='-' ||
                    (editor ? command=='N' : (command=='C' || command=='G')),
                    "unknown command / closed stream");
            int requested = editor ? editor->value.load() : 0;
            if(recallOnly) require(!requested,"recall gesture not allowed");
            render(command,requested,paired);
            if (recallOnly && command!='.')
                std::cerr << "RECALL cmd=" << char(command) << " batch=" << seq
                          << " paired=" << paired << " parameterWrites=0" << '\n';
            else if (paired && command!='.')
                std::cerr << "CHORD cmd=" << char(command) << " batch=" << seq
                          << " pitches=" << (key?"60,67":"off") << " mono=" << applied << '\n';
            else if (command!='.')
                std::cerr << "LIVE cmd=" << char(command) << " batch=" << seq
                          << " pitch=" << key << " bypass=" << applied << '\n';
            require(std::fputc(seq & 255,replies)!=EOF &&
                    (!editor || std::fputc(seq>>8,replies)!=EOF) &&
                    std::fputc(command,replies)!=EOF &&
                    (!editor || std::fputc(applied,replies)!=EOF) &&
                    std::fwrite(pcm.data(),sizeof(int16_t),pcm.size(),replies)==pcm.size() &&
                    std::fflush(replies)==0,"PCM transport");
            if (editor) editor->completed.store(seq+1);
        }
        throw std::runtime_error("batch limit");
    }
};
} // namespace ayaori::probe
