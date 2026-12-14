// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <string>

namespace ayaori {
// Stable wire IDs 1..16. Neither Master nor buses consume a track ID.
inline constexpr int LegacyTracks = 3, MaxTracks = 16;
}

namespace ayaori::devices {
inline constexpr int Master=MaxTracks, FirstBus=Master+1, MaxBuses=4, BusCount=FirstBus+MaxBuses;
struct Submix {
    std::string name; // Empty slots are not in the graph.
    int gain=100;
    bool mute=false, pinned=false;
    int pan=50;
    bool operator==(const Submix&) const = default;
};

// Bit 0 feeds Master; bits 1..4 feed submixes. A zero mask is deliberately
// silent. Edges are always post-inserts, post-fader and at unity gain.
struct Routing {
    std::array<Submix,MaxBuses> groups{};
    int masterPan=50;
    std::array<int,BusCount> outputs=[]{
        std::array<int,BusCount> out{};
        out.fill(1);
        out[Master]=0;
        return out;
    }();
    bool operator==(const Routing&) const = default;
    static constexpr int bit(int dest) noexcept {
        return dest>=Master && dest<BusCount ? 1<<(dest-Master) : 0;
    }
    bool exists(int bus) const noexcept {
        return bus>=0 && bus<BusCount && (bus<=Master || !groups[bus-FirstBus].name.empty());
    }
    bool feeds(int source,int dest) const noexcept {
        return source>=0 && source<BusCount && (outputs[source]&bit(dest));
    }
    // Kahn walk with a fixed maximum. Also rejects cycles in disconnected
    // subgraphs, dormant endpoints and invalid destination masks on load.
    int order(std::array<int,MaxBuses>& result) const noexcept {
        int pending=0,n=0;
        for(int i=FirstBus;i<BusCount;++i)if(exists(i))pending|=bit(i);
        for(auto mask:outputs)if(mask&~(1|pending))return -1;
        if(outputs[Master])return -1;
        while(pending) {
            int destinations=0;
            for(int i=FirstBus;i<BusCount;++i)if(pending&bit(i))destinations|=outputs[i];
            const int ready=pending&~destinations;
            if(!ready)return -1;
            for(int i=FirstBus;i<BusCount;++i)if(ready&bit(i))result[n++]=i;
            pending&=~ready;
        }
        return n;
    }
    bool valid() const noexcept {
        if(masterPan<0 || masterPan>100)return false;
        std::array<int,MaxBuses> result{};
        for(int i=FirstBus;i<BusCount;++i) {
            const auto& g=groups[i-FirstBus];
            if(g.gain<0 || g.gain>100 || g.pan<0 || g.pan>100 || g.name.size()>192)return false;
            if(!exists(i) && (g!=Submix{} || outputs[i]!=1))return false;
        }
        return order(result)>=0;
    }
    bool connect(int source,int dest,bool only=false) noexcept {
        if(source==Master || !exists(source) || dest<Master || !exists(dest))return false;
        const int before=outputs[source];
        outputs[source]=only?bit(dest):before^bit(dest);
        if(valid())return true;
        outputs[source]=before;
        return false;
    }
    void remove(int i) {
        if(i<FirstBus || !exists(i))return;
        // Never silently unmute or add a new direct path on deletion.
        for(auto& mask:outputs)mask&=~bit(i);
        outputs[i]=1;
        groups[i-FirstBus]={};
    }
};
}
