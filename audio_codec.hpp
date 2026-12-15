// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include <ostream>
#include <stdexcept>

namespace ayaori {
// The first surviving track stores the recording inline as before. Other
// owners reference it by an earlier, direct track number within this file.
// IDs are recomputed on save; removing/replacing that track is harmless.
struct AudioReferences {
    std::array<int,MaxTracks> owner{};
    bool needed=false;
    explicit AudioReferences(const Song& song){
        for(int t=0;t<MaxTracks;++t){
            owner[t]=t;
            const auto& slot=song.tracks[t].sample;
            if(!slot.data)continue;
            for(int i=0;i<t;++i)if(song.tracks[i].sample.data==slot.data){
                owner[t]=i;break;
            }
            needed|=slot.region || slot.first || slot.last || owner[t]!=t;
        }
    }
    void write(std::ostream& out,const Song& song) const{
        out<<"{\"version\":1,\"rows\":[";
        bool comma=false;
        for(int t=0;t<MaxTracks;++t){
            const auto& slot=song.tracks[t].sample;
            if(!slot.region && !slot.first && !slot.last && owner[t]==t)continue;
            if(comma)out<<',';
            comma=true;
            out<<'['<<t+1<<','<<owner[t]+1<<','<<slot.rootKey<<','<<slot.first<<','<<slot.last;
            if(slot.region){
                const auto& r=*slot.region;
                out<<','<<r.tick<<','<<int(r.mode)<<','<<r.cents<<','<<int(r.fit)<<','<<r.amount<<','<<r.repeats;
                if(r.mode==AudioMode::Vocal)out<<','<<r.formant;
            }
            out<<']';
        }
        out<<"]}";
    }
};
template<class Token,class Number,class Signed,class Peek>
void readAudioClips(Song& song,Token token,Number number,Signed signedNumber,Peek starts){
    auto require=[](bool valid){if(!valid)throw std::runtime_error("Invalid audio clip");};
    token("{\"version\":");require(number()==1);token(",\"rows\":[");
    std::array<bool,MaxTracks> inlineSource{};
    for(int t=0;t<MaxTracks;++t)inlineSource[t]=bool(song.tracks[t].sample.data);
    int prior=0;
    do{
        if(prior)token(",");
        token("[");const int row=number();require(row>prior && row<=MaxTracks);prior=row;
        token(",");const int source=number();require(source>0 && source<=row && inlineSource[source-1]);
        auto& slot=song.tracks[row-1].sample;
        token(",");int root=number();
        if(row==source)require(slot.rootKey==root);
        else{
            require(!slot.data);
            slot.data=song.tracks[source-1].sample.data;
            slot.rootKey=root;
        }
        token(",");slot.first=number();token(",");slot.last=number();
        if(starts(',')){
            auto& r=slot.region.emplace();
            token(",");r.tick=number();
            token(",");r.mode=AudioMode(number());
            token(",");r.cents=signedNumber();
            token(",");r.fit=AudioFit(number());
            token(",");r.amount=number();
            token(",");r.repeats=number();
            if(r.mode==AudioMode::Vocal){token(",");r.formant=signedNumber();}
        }
        require(slot.valid() && (slot.region || slot.first || slot.last || row!=source));
        token("]");
    }while(starts(','));
    token("]");token("}");
}
}
