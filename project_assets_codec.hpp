// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "project_assets.hpp"
#include "control_codec.hpp"
#include "sample_codec.hpp"
#include <ostream>

namespace ayaori::assets {
inline void write(std::ostream& out,const Song& s,bool fine){
    auto field=[&](std::optional<int> x){
        out<<',';
        if(x)out<<*x;else out<<"null";
    };
    out<<"{\"version\":1,\"links\":[";
    bool comma=false;
    for(int t=0;t<MaxTracks;++t)for(int i:{0,1}){
        const auto& c=s.tracks[t].clips[i];
        if(!c.pattern)continue;
        if(comma)out<<',';
        comma=true;
        out<<'['<<2*t+i+1<<','<<c.pattern<<']';
    }
    out<<"],\"emptyAudio\":[";
    comma=false;
    for(int t=0;t<MaxTracks;++t)if(s.tracks[t].emptyAudio){
        if(comma)out<<',';
        comma=true;out<<t+1;
    }
    out<<"],\"patterns\":[";
    comma=false;
    for(const auto& item:s.retainedPatterns){
        if(comma)out<<',';
        comma=true;
        out<<'['<<item.clip.id<<','<<item.source<<",[";
        bool more=false;
        for(const auto& n:item.clip.notes){
            if(more)out<<',';
            more=true;
            out<<'['<<n.id<<','<<n.tick<<','<<n.length<<','<<n.pitch<<','<<n.velocity<<','
               <<n.fine<<','<<n.pan<<','<<n.colorGroup<<','<<int(n.slideNote)<<",[";
            bool attached=false;
            for(const auto& a:n.slides){
                if(attached)out<<',';
                attached=true;
                out<<'['<<a.offset<<','<<a.length<<','<<a.pitch;
                field(a.fine);field(a.pan);field(a.volume);
                out<<']';
            }
            out<<"]]";
        }
        out<<"]]";
    }
    out<<"],\"automation\":[";
    comma=false;
    bool boundCurves=false;
    for(const auto& a:s.retainedAutomation){
        if(comma)out<<',';
        comma=true;
        boundCurves|=bound(a.target);
        out<<'['<<a.id<<','<<int(a.target.param)<<','<<a.target.owner<<','<<a.first<<','<<a.end<<','<<a.lane+1<<",[";
        bool more=false;
        for(const auto& k:a.keys){
            if(more)out<<',';
            more=true;
            out<<'['<<k.tick<<','<<k.value<<','<<int(k.hold);
            if(fine)out<<','<<k.tension;
            out<<']';
        }
        out<<"]]";
    }
    out<<"],\"bindings\":";
    if(boundCurves)writeControlBindings(out,s.retainedAutomation);
    else out<<"null";
    out<<",\"audio\":[";
    comma=false;
    for(const auto& a:s.retainedAudio){
        if(comma)out<<',';
        comma=true;
        const auto& r=*a.region;
        out<<'['<<a.rootKey<<','<<a.first<<','<<a.last<<','<<int(r.mode)<<','<<r.cents<<','
           <<int(r.fit)<<','<<r.amount<<','<<r.repeats<<','<<r.formant<<',';
        controlWire::label(out,r.label);
        for(const auto& f:r.fades)out<<','<<f.duration<<','<<f.tension<<','<<int(f.smooth);
        out<<','<<a.data->rate<<','<<a.data->channels<<",\"";
        codec::writeSource(out,*a.data,s.storage.folder);out<<"\"]";
    }
    out<<"]}";
}

template<class Token,class Number,class Signed,class Optional,class Peek>
void read(Song& s,std::string_view& in,Token token,Number number,Signed signedNumber,Optional optional,Peek starts,bool fine){
    auto require=[](bool ok){if(!ok)throw std::runtime_error("Invalid project assets");};
    auto flag=[&]{int n=number();require(n<2);return bool(n);};
    auto list=[&](int limit,auto entry){
        token("[");
        for(int i=0;!starts(']');++i){
            require(i<limit);
            if(i)token(",");
            entry();
        }
        token("]");
    };
    token("{\"version\":");require(number()==1);
    token(",\"links\":");
    int previous=0;
    list(2*MaxTracks,[&]{
        token("[");const int i=number();token(",");const int id=number();token("]");
        require(i>previous && i<=2*MaxTracks && id>0);
        auto& clip=s.tracks[(i-1)/2].clips[(i-1)%2];
        require(!clip.notes.empty());clip.pattern=id;previous=i;
    });
    token(",\"emptyAudio\":");
    previous=0;
    list(MaxTracks,[&]{
        const int t=number();require(t>previous && t<=MaxTracks);
        s.tracks[t-1].emptyAudio=true;previous=t;
    });
    int notes=0,slides=0;
    token(",\"patterns\":");
    list(MaxPlaylistClips,[&]{
        auto& p=s.retainedPatterns.emplace_back();
        token("[");p.clip.id=number();token(",");p.source=number();token(",");
        list(MaxNotes,[&]{
            require(++notes<=2*MaxTracks*MaxNotes);
            auto& n=p.clip.notes.emplace_back();
            token("[");n.id=number();token(",");n.tick=number();token(",");n.length=number();
            token(",");n.pitch=number();token(",");n.velocity=number();token(",");n.fine=signedNumber();
            token(",");n.pan=signedNumber();token(",");n.colorGroup=number();token(",");n.slideNote=flag();
            token(",");
            list(MaxSlides,[&]{
                require(++slides<=2*MaxTracks*MaxNotes);
                auto& a=n.slides.emplace_back();
                token("[");a.offset=number();token(",");a.length=number();token(",");a.pitch=signedNumber();
                token(",");a.fine=optional();token(",");a.pan=optional();token(",");a.volume=optional();token("]");
            });
            token("]");
        });
        token("]");
    });
    token(",\"automation\":");
    bool boundCurves=false;
    list(MaxPlaylistClips,[&]{
        auto& a=s.retainedAutomation.emplace_back();
        token("[");a.id=number();token(",");a.target.param=Param(number());token(",");a.target.owner=number();
        token(",");a.first=number();token(",");a.end=number();token(",");a.lane=number()-1;
        token(",");
        list(256,[&]{
            auto& k=a.keys.emplace_back();
            token("[");k.tick=number();token(",");k.value=number();token(",");k.hold=flag();
            if(fine){token(",");k.tension=signedNumber();}
            token("]");
        });
        token("]");
        boundCurves|=bound(a.target);
    });
    token(",\"bindings\":");
    if(boundCurves)readControlBindings(in,s.retainedAutomation);
    else token("null");
    token(",\"audio\":");
    size_t pcm=0;
    list(MaxAudioClips,[&]{
        auto& a=s.retainedAudio.emplace_back();
        auto& r=a.region.emplace();
        token("[");a.rootKey=number();token(",");a.first=number();token(",");a.last=number();
        token(",");r.mode=AudioMode(number());token(",");r.cents=signedNumber();
        token(",");r.fit=AudioFit(number());token(",");r.amount=number();token(",");r.repeats=number();
        token(",");r.formant=signedNumber();token(",");
        controlWire::Reader label{in,"Invalid recording name"};
        r.label=label.bytes();in=label.text;
        for(auto& f:r.fades){
            token(",");f.duration=signedNumber();token(",");f.tension=signedNumber();token(",");f.smooth=flag();
        }
        token(",");const int rate=number();token(",");const int channels=number();
        token(",\"");const auto end=in.find('"');require(end!=in.npos);
        a.data=codec::readSource(rate,channels,in.substr(0,end));
        require(a.data && a.valid());
        pcm+=a.data->pcm.size();require(pcm<=size_t(MaxTracks)*MaxPcmSamples);
        in.remove_prefix(end+1);token("]");
    });
    require(needed(s));token("}");
}
} // namespace ayaori::assets
