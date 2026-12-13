// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "live_wire.hpp"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#else
#include <unistd.h>
#endif

namespace liveworker {
struct CloseFile { void operator()(std::FILE* f) const noexcept { std::fclose(f); } };
using Replies=std::unique_ptr<std::FILE,CloseFile>;
inline Replies reserve() {
    // Third-party code may print banners: reserve the reply channel before loading it.
    std::fflush(stdout);
#ifdef _WIN32
    int fd=_dup(_fileno(stdout));
    if(fd<0 || _dup2(_fileno(stderr),_fileno(stdout))<0 ||
       _setmode(fd,_O_BINARY)<0 || _setmode(_fileno(stdin),_O_BINARY)<0)
        throw std::runtime_error("Cannot reserve live pipes");
    auto* out=_fdopen(fd,"wb");
#else
    int fd=dup(STDOUT_FILENO);
    if(fd<0 || dup2(STDERR_FILENO,STDOUT_FILENO)<0)
        throw std::runtime_error("Cannot reserve live pipes");
    auto* out=fdopen(fd,"wb");
#endif
    if(!out)throw std::runtime_error("Cannot open live reply pipe");
    return Replies(out);
}

template<class T> void send(std::FILE* to,const T& r) {
    if(std::fwrite(&r,1,sizeof r,to)!=sizeof r || std::fflush(to))
        throw std::runtime_error("Broken live reply pipe");
}

template<class Plugin> void serve(Plugin& c,std::FILE* out,const std::vector<uint8_t>& state) {
    namespace k=ayaori::keys;
    using namespace Steinberg::Vst;
    c.start(k::RateHz,k::Frames,false,&state,kRealtime);
    if(c.processor->getLatencySamples()!=0)
        throw std::runtime_error("Live instrument reports non-zero latency");
    std::array<bool,128> held{};
    EventList events(128);
    std::array<float,k::Frames> left{},right{};
    float* pair[]{left.data(),right.data()};
    AudioBusBuffers output{};
    output.numChannels=2;
    output.channelBuffers32=pair;
    ProcessContext context{};
    context.sampleRate=k::RateHz;
    ProcessData input{};
    input.processMode=kRealtime;
    input.symbolicSampleSize=kSample32;
    input.numSamples=k::Frames;
    input.numOutputs=1;
    input.outputs=&output;
    input.inputEvents=&events;
    input.processContext=&context;
    send(out,k::Hello{});
    for(uint32_t seq=0;;++seq) {
        k::Request req;
        if(std::fread(&req,1,sizeof req,stdin)!=sizeof req || req.magic!=k::Magic ||
           req.sequence!=seq || req.reserved || req.count>k::MaxEvents ||
           (req.op!=k::Op::Pull && (req.count || (req.op!=k::Op::Quiet && req.op!=k::Op::Close))))
            throw std::runtime_error("Invalid live request");
        events.clear();
        const auto note=[&](int key,int velocity,int offset) {
            Event e{};
            e.flags=Event::kIsLive;
            e.sampleOffset=offset;
            if(velocity) {
                e.type=Event::kNoteOnEvent;
                e.noteOn.noteId=key+1;
                e.noteOn.pitch=static_cast<int16_t>(key);
                e.noteOn.velocity=float(velocity)/127.f;
            } else {
                e.type=Event::kNoteOffEvent;
                e.noteOff.noteId=key+1;
                e.noteOff.pitch=static_cast<int16_t>(key);
            }
            if(events.addEvent(e)!=Steinberg::kResultOk)throw std::runtime_error("Live event overflow");
            held[key]=velocity!=0;
        };
        if(req.op==k::Op::Pull) {
            for(int i=0;i<req.count;++i) {
                const auto [key,velocity]=req.events[i];
                if(key>=128 || velocity>=128)throw std::runtime_error("Invalid live note");
                if(held[key])note(key,0,i);
                if(velocity)note(key,velocity,i);
            }
        } else {
            for(int key=0;key<128;++key)if(held[key])note(key,0,0);
        }
        output.silenceFlags=0;
        left.fill(0);
        right.fill(0);
        if(c.processor->process(input)!=Steinberg::kResultOk)throw std::runtime_error("Live processing failed");
        context.projectTimeSamples+=k::Frames;
        if(req.op==k::Op::Close)break;
        k::Packet packet;
        packet.sequence=seq;
        for(int i=0;i<k::Frames;++i) {
            if(!std::isfinite(left[i]) || !std::isfinite(right[i]))throw std::runtime_error("Invalid live audio");
            packet.stereo[2*i]=std::clamp(left[i],-1.f,1.f);
            packet.stereo[2*i+1]=std::clamp(right[i],-1.f,1.f);
        }
        send(out,packet);
    }
    c.stop();
}
}
