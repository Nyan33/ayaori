// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "engine.hpp"
#include "sample_codec.hpp"
#include <ostream>
#include <stdexcept>

namespace ayaori {
inline bool audioLanesNeeded(const Song& song){
    if(song.autoCrossfade)return true;
    for(const auto& track:song.tracks)
        if(const auto& r=track.sample.region;r &&
           (!track.extraAudio.empty() || !r->label.empty() || r->fades!=std::array<AudioFade,2>{}))return true;
    return false;
}
inline void writeAudioLanes(std::ostream& out,const Song& song){
    // References 1..16 are the existing per-track PCM sources, including
    // samplers generated from any layer. New sources follow in file order.
    std::vector<SamplePtr> media;
    for(const auto& t:song.tracks)media.push_back(t.sample.data);
    out<<"{\"version\":1,\"auto\":"<<int(song.autoCrossfade)<<",\"clips\":[";
    bool comma=false;
    for(int t=0;t<MaxTracks;++t){
        const auto& row=song.tracks[t];
        for(int i=0;i<row.audioCount();++i){
            const auto& slot=row.audioAt(i);
            const auto& r=*slot.region;
            if(!i && r.label.empty() && r.fades==std::array<AudioFade,2>{})continue;
            if(comma)out<<',';
            comma=true;
            out<<'['<<t+1<<','<<i<<",\"";
            constexpr std::string_view hex="0123456789abcdef";
            for(unsigned char c:r.label)out<<hex[c>>4]<<hex[c&15];
            out<<'"';
            for(const auto& f:r.fades)out<<','<<f.duration<<','<<f.tension<<','<<int(f.smooth);
            if(i){
                out<<','<<slot.rootKey<<','<<slot.first<<','<<slot.last<<','<<r.tick<<','<<int(r.mode)
                   <<','<<r.cents<<','<<int(r.fit)<<','<<r.amount<<','<<r.repeats<<','<<r.formant<<',';
                const auto found=std::find(media.begin(),media.end(),slot.data);
                if(found==media.end()){
                    out<<'['<<slot.data->rate<<','<<slot.data->channels<<",\"";
                    codec::writeSource(out,*slot.data,song.storage.folder);out<<"\"]";
                    media.push_back(slot.data);
                }else out<<(found-media.begin()+1);
            }
            out<<']';
        }
    }
    out<<"]}";
}
template<class Token,class Number,class Signed,class Peek>
void readAudioLanes(Song& song,std::string_view& in,Token token,Number number,Signed signedNumber,Peek starts){
    auto require=[](bool ok){if(!ok)throw std::runtime_error("Invalid audio lane");};
    std::vector<SamplePtr> media;
    int count=0;
    for(const auto& row:song.tracks){media.push_back(row.sample.data);count+=row.audioCount();}
    auto flag=[&]{int n=number();require(n<2);return bool(n);};
    auto quoted=[&]{
        token("\"");const auto end=in.find('"');require(end!=in.npos);
        const auto value=in.substr(0,end);in.remove_prefix(end+1);return value;
    };
    token("{\"version\":");require(number()==1);
    token(",\"auto\":");song.autoCrossfade=flag();
    token(",\"clips\":[");
    std::pair<int,int> previous{};
    while(!starts(']')){
        if(previous.first)token(",");
        token("[");const int lane=number();token(",");const int index=number();
        require(lane>=1 && lane<=MaxTracks && std::pair{lane,index}>previous);
        previous={lane,index};
        auto& row=song.tracks[lane-1];
        require(row.active && row.sample.region && (!index || index==row.audioCount()));
        if(index){
            require(++count<=MaxAudioClips);
            row.extraAudio.emplace_back().region.emplace();
        }
        auto& slot=row.audioAt(index);
        auto& r=*slot.region;
        token(",");const auto label=quoted();
        require(label.size()<=384 && label.size()%2==0 && VstBinding::hex(label,label.size()));
        const auto nibble=[](char c){return c<='9'?c-'0':c-'a'+10;};
        for(size_t j=0;j<label.size();j+=2)r.label.push_back(char(nibble(label[j])*16+nibble(label[j+1])));
        for(auto& f:r.fades){
            token(",");f.duration=signedNumber();token(",");f.tension=signedNumber();
            token(",");f.smooth=flag();require(f.valid());
        }
        if(index){
            token(",");slot.rootKey=number();token(",");slot.first=number();token(",");slot.last=number();
            token(",");r.tick=number();token(",");r.mode=AudioMode(number());token(",");r.cents=signedNumber();
            token(",");r.fit=AudioFit(number());token(",");r.amount=number();token(",");r.repeats=number();
            token(",");r.formant=signedNumber();token(",");
            if(starts('[')){
                token("[");const int rate=number();token(",");const int channels=number();token(",");
                slot.data=codec::readSource(rate,channels,quoted());token("]");
                media.push_back(slot.data);
            }else{
                const int ref=number();
                require(ref>0 && ref<=int(media.size()) && media[ref-1]);
                slot.data=media[ref-1];
            }
        }else require(!r.label.empty() || r.fades!=std::array<AudioFade,2>{});
        require(slot.valid());token("]");
    }
    require(song.autoCrossfade || previous.first);
    token("]");token("}");
}
}
