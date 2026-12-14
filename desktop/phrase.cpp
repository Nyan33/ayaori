// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <algorithm>
#include <bit>

namespace ui {
Roll::Passage Roll::passage() const {
    const auto& track=w.song.tracks[w.track];
    const int base=track.start(w.slot),source=track.placements[w.slot].source;
    const int first=track.visibleStart(w.slot),end=track.end(w.slot);
    // Extending A can partially or wholly cover B. Number only passages
    // actually playing, keeping their original phase in the source clip.
    if(first>=end)return {base,base,base,0,0};
    const int at=referenceTick>=first && referenceTick<end?referenceTick:first;
    const int start=(first-base)/source,current=(at-base)/source;
    const int origin=base+current*source;
    return {origin,std::max(first,origin),std::min(end,origin+source),
            current-start+1,(end-base+source-1)/source-start};
}

void Roll::refreshGuides(){
    guides.clear();
    const auto pass=passage();
    if(w.mode!=View::Piano || !pass.placed())return;
    const int first=std::max(pass.first,pass.origin+page.first);
    const int last=std::min(pass.end,pass.origin+page.end());
    if(first>=last)return;
    // Use the same placement rules as the audio plan. A source from the
    // neighbouring B slot may be playing over the fourth occurrence of A.
    // No IDs or velocity handles: a guide can never become an edit target.
    for(int t=0;t<int(w.song.tracks.size());++t){
        if(t==w.track || !w.song.tracks[t].active)continue;
        forEachPlacedNote(w.song,t,[&](const Note& n,int tick,int length){
            const int begin=std::max(tick,pass.first),end=std::min(tick+length,pass.end);
            if(begin<end)guides.push_back({t,begin-pass.origin,end-begin,n.pitch});
        },first,last);
    }
}
namespace {
constexpr int letters[]{0,2,4,5,7,9,11};
constexpr int signedOffset(int semitone){
    return (semitone+30)%12-6;
}
struct Spelling {
    int letter;
    int offset;
};
Spelling spell(Scale key,int pc){
    // For seven-note modes, prefer one different letter per scale degree.
    // Choose the enharmonic root that needs the fewest accidentals. On
    // uncommon scales and between degrees use the key's prevailing sign.
    const auto mask=modes[key.mode].degrees;
    const bool diatonic=std::popcount(mask)==7;
    int cost=100,winner=0;
    bool flat=key.root==3 || key.root==5 || key.root==8 || key.root==10;
    if(diatonic){
        for(int root=0;root<7;++root){
            const auto accidental=signedOffset(key.root-letters[root]);
            if(std::abs(accidental)>1)continue;
            int next=0,pref=0,grade=std::abs(accidental);
            for(int i=0;i<12;++i)if(mask&(1u<<i)){
                const int delta=signedOffset(key.root+i-letters[(root+next++)%7]);
                grade+=delta*delta;
                pref+=delta;
            }
            if(grade<cost){cost=grade;winner=root;flat=pref<0;}
        }
        const int distance=(pc+12-key.root)%12;
        if(mask&(1u<<distance)){
            int index=std::popcount(mask&((1u<<distance)-1));
            const int letter=(winner+index)%7;
            return {letter,signedOffset(pc-letters[letter])};
        }
    }
    for(int i=0;i<7;++i)if(letters[i]==pc)return {i,0};
    for(int i=0;i<7;++i)if(letters[i]>pc)return flat&&key.mode?Spelling{i,-1}:Spelling{i-1,1};
    return {6,0};
}
QString format(Spelling name){
    return QString(QLatin1Char("CDEFGAB"[name.letter]))+
        QString(std::abs(name.offset),QChar(name.offset<0?0x266d:0x266f));
}
}
QString pitchLabel(int pitch,NoteLabels labels){
    if(labels==NoteLabels::Automatic)return noteName(pitch);
    return tonicName(pitch%12,0,labels)+QString::number(pitch/12-1);
}
QString Roll::pitchName(int pitch) const{
    auto key=scale();
    if(w.prefs.noteLabels!=NoteLabels::Automatic || !key.mode)
        return pitchLabel(pitch,w.prefs.noteLabels);
    const auto name=spell(key,pitch%12);
    const int octave=(pitch-letters[name.letter]-name.offset)/12-1;
    return format(name)+QString::number(octave);
}
QString tonicName(int root,int mode,NoteLabels labels){
    if(labels==NoteLabels::Automatic)return format(spell({root,mode,false},root));
    // Fixed spelling always uses a natural key or a single accidental.
    // In particular, switching away from B♯ or C♭ must fix the octave too.
    auto name=spell({root,0,false},root);
    if(labels==NoteLabels::Flats && name.offset==1)name={name.letter+1,-1};
    return format(name);
}
}
