// SPDX-License-Identifier: GPL-3.0-only
#include "../engine.hpp"
#include "../export.hpp"
#include <algorithm>
#include "../project.hpp"
#include "../src/devices/player.hpp"
#include "../src/devices/ay_effect.hpp"
#include <iostream>
using namespace ayaori;
int main(int argc,char** argv) try {
    if(argc!=3)return 2;
    const auto mod=std::make_shared<sdk::Module>(sdk::TrustedBuild{argv[1],argv[2]});
    if(mod->metadata().id!="org.ayaori.neptunia" || mod->metadata().version!="1.0.0")return 3;
    auto factory=[&](int,const devices::Slot& slot,int rate){
        const auto& p=std::get<devices::Neptunia>(slot.settings);
        sdk::Instance control(*mod,rate);
        const float settings[]{p.transposeCents/100.f,p.formantCents/100.f,p.correction/100.f,
            float(p.speedMs),float(p.glideMs),float(p.chromatic),float(p.tonic),float(p.scale)};
        for(unsigned n=0;n<8;++n)if(!control.set(8201+n,settings[n]))throw std::runtime_error("Neptunia parameters");
        return std::make_unique<devices::AyEffect>(mod,*mod,rate,control.save(),devices::neptuniaLatency(rate));
    };
    constexpr int frames=16000;
    using Audio=std::array<float,2*frames>;
    const auto make=[&](bool external,int mix,int count,bool on,int hz){
        auto song=std::unique_ptr<Song>(new Song(demo()));
        auto& fx=song->rack.bus[devices::Master];
        fx={};
        for(int i=0;i<count;++i){
            devices::Neptunia params;
            if(external)params.binarySha=mod->metadata().sha256;
            params.enabled=on;params.transposeCents=700;params.formantCents=-300;
            if(!fx.insert(i,params,mix))throw std::runtime_error("bad slot");
        }
        auto reopened=std::unique_ptr<Song>(new Song(decode(encode(*song))));
        if(*reopened!=*song)throw std::runtime_error("Effect settings changed after reopening");
        auto plan=std::unique_ptr<Plan>(new Plan(compile(*reopened,hz)));
        if(external)plan->externalEffects=factory;
        auto player=std::make_unique<devices::Player>(*plan);
        Audio out;
        player->render(*plan,0,frames,out.data());
        // Multi-format export must not drop the approved effect when it
        // changes from the playback block size to its 2048-frame fan-out.
        if(external && on && mix==100){
            ExportSpec opts;opts.rate=hz;opts.end=2*PPQ;
            size_t compared=0;
            streamExport(*reopened,opts,[&](int bus,std::span<const float> pcm){
                const auto n=std::min(pcm.size(),out.size()-compared);
                if(bus!=int(Bus::Mix) || !std::equal(pcm.begin(),pcm.begin()+n,out.begin()+compared))
                    throw std::runtime_error("Neptunia export differs from Studio playback");
                compared+=n;
            },nullptr,{},{},{},factory);
            if(compared!=out.size())throw std::runtime_error("Truncated Neptunia stream");
        }
        return out;
    };
    for(int hz:{44100,48000,96000}){
        const auto dry=make(false,0,0,false,hz);
        if(dry!=make(true,100,2,false,hz))return 4;
        for(int count:{1,2})for(int mix:{0,30,100}){
            auto a=make(false,mix,count,true,hz);
            const auto b=make(true,mix,count,true,hz);
            if(a!=b){std::cerr<<"Mixer output differed at "<<hz<<" Hz, "<<count<<" slots, mix "<<mix<<'\n';return 5;}
            if(mix!=0 && a==dry)return 6;
        }
    }
    std::cout<<"Neptunia .ayplug in Studio Player: 44.1/48/96 kHz, 1/2 slots, mix 0/30/100, bypass. Exact built-in PCM and matching export stream.\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
