// SPDX-License-Identifier: GPL-3.0-only
#include "window.hpp"
#include <algorithm>
#include <memory>

namespace ui {
bool Roll::highlighted(const Note& n) const{
    if(drag && drag->action==Action::Copy && n.id>=drag->nextId)return true;
    if(!marquee)return chosen(n.id);
    return (marquee->additive && chosen(n.id)) ||
           marquee->area().intersected(gridRect()).intersects(noteRect(n));
}
void Roll::readySelection(){
    // Project/clip changes and undo can discard previously selected IDs.
    // In particular, IDs are allowed to reappear after undo followed by an
    // unrelated insert. Never let a dead selection latch onto a new note.
    if(selected<0 || !selectionIds.contains(selected))selectionIds.clear();
    else if(!selectionIds.empty()){
        std::unordered_set<int> present;
        for(const auto& n:w.clip().notes)if(selectionIds.contains(n.id))present.insert(n.id);
        selectionIds=std::move(present);
    }
    const bool piano=w.mode==View::Piano;
    w.selectNotesAction->setEnabled(piano && !w.clip().notes.empty());
    w.duplicateNotesAction->setEnabled(piano && selected>=0 && activeSlide<0);
    // Keep an explicit whole-clip command in both editors. Ctrl+D must
    // never fall back to duplicating the entire clip in the note editor.
    w.duplicateAction->setShortcut(piano?QKeySequence("Ctrl+Shift+D"):QKeySequence("Ctrl+D"));
}
void Roll::selectNotes(std::unordered_set<int> ids){
    activeSlide=-1;
    selected=-1;
    selectionIds=std::move(ids);
    for(const auto& n:w.clip().notes)if(selectionIds.contains(n.id)){selected=n.id;break;}
    readySelection();update();
}
void Roll::selectAllNotes(){
    if(gesture())return;
    std::unordered_set<int> ids;
    for(const auto& n:w.clip().notes)ids.insert(n.id);
    selectNotes(std::move(ids));
}
std::vector<Note> Roll::chosenNotes() const{
    std::vector<Note> notes;
    for(const auto& n:w.clip().notes)if(chosen(n.id))notes.push_back(n);
    return notes;
}
void Roll::duplicateNotes(){
    if(gesture() || activeSlide>=0)return;
    const auto source=chosenNotes();
    int tail=0;
    for(const auto& n:source)tail=std::max(tail,n.tick+n.length);
    insertNotes(source,tail);
}
void Roll::insertNotes(const std::vector<Note>& source,int at){
    if(source.empty() || gesture())return;
    auto& notes=w.clip().notes;
    if(notes.size()+source.size()>MaxNotes || w.song.nextId>1000000000-int(source.size())){
        w.status->setText("Not enough room for every selected note.");
        return;
    }
    const int first=std::min_element(source.begin(),source.end(),
                [](const auto& a,const auto& b){return a.tick<b.tick;})->tick;
    const int displacement=at-first;
    int tail=0;
    for(const auto& n:source){
        const int start=n.tick+displacement;
        const int end=start+n.length;
        tail=std::max(tail,end);
        if(std::any_of(notes.begin(),notes.end(),[&](const auto& other){
            return other.colorGroup==n.colorGroup && other.slideNote==n.slideNote &&
                   other.pitch==n.pitch && other.tick<end && start<other.tick+other.length;
        })){
            w.status->setText("This group already has a note of that pitch here.");
            return;
        }
    }
    auto before=std::make_unique<Song>(w.song);
    if(!extendThrough(tail))return;
    std::unordered_set<int> ids;
    for(auto n:source){
        n.id=w.song.nextId++;
        n.tick+=displacement;
        ids.insert(n.id);
        notes.push_back(std::move(n));
    }
    if(!w.commit(*before))return;
    selectNotes(std::move(ids));
    revealTime(at);
}
}
