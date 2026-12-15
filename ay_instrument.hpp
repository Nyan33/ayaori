// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "vst_binding.hpp"
#include <array>

namespace ayaori {
// Portable identity, capabilities and opaque program only. Paths and permission
// to execute either binary are deliberately NOT part of the song.
struct AyBinding {
    static constexpr size_t MaxState=131072;
    std::string id,binarySha;
    std::vector<uint8_t> state;
    bool glide=false;
    int firstKey=-1,lastKey=-1;
    // Optional immutable AY media, separate from the opaque processor state.
    // Only the digest belongs in a project, never the selected file's path.
    std::string bankSha;
    bool command(int pitch) const noexcept {
        return firstKey>=0 && pitch>=firstKey && pitch<=lastKey;
    }
    bool valid() const noexcept {
        if(id.empty() || id.size()>127 || !VstBinding::hex(binarySha,64) ||
           state.empty() || state.size()>MaxState || (!bankSha.empty() && !VstBinding::hex(bankSha,64)) ||
           !((firstKey==-1 && lastKey==-1) || (firstKey>=0 && firstKey<=lastKey && lastKey<=127)))return false;
        int dots=0;char prev='.';
        for(char c:id){
            const bool letter=c>='a'&&c<='z';
            if(prev=='.' && !letter)return false;
            if(c=='.'){if(prev=='-')return false;++dots;}
            else if(!letter && (c<'0'||c>'9') && c!='-')return false;
            prev=c;
        }
        return dots>=2 && prev!='.' && prev!='-';
    }
    bool operator==(const AyBinding&) const=default;
};
struct AySource {
    std::shared_ptr<const AyBinding> binding;
    bool command(int pitch) const noexcept { return binding && binding->command(pitch); }
    bool operator==(const AySource& other) const {
        return binding==other.binding || (binding && other.binding && *binding==*other.binding);
    }
};
// Worker-created, immutable and block-addressable. Silent gaps take no space;
// rendering never enters a native plug-in or decodes opaque state.
struct AyStem {
    static constexpr int Block=256;
    struct Chunk {int index;std::array<float,2*Block> pcm;};
    int rate=0,frames=0;
    std::vector<Chunk> chunks;
};
} // namespace ayaori
