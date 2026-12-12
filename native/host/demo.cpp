// SPDX-License-Identifier: GPL-3.0-only
// "Split Cartridge": original eight-bar cue and two native arrangements.
// Write editable MIDI + patch data, never a recording or a ROM sample.
#include "midi.hpp"
#include <iostream>

namespace {
using namespace ay;
using U=uint32_t;
using Bytes=std::vector<uint8_t>;
void send(const fs::path& path,const Bytes& bytes) {
    check(!fs::exists(path),"choose a new output basename");
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    out.close();check(bool(out),"write failed");
}
void big(Bytes& out,U value,int size) {
    while(size--)out.push_back(uint8_t(value>>(8*size)));
}
void delta(Bytes& out,U n) {
    if(n>=128) {
        Bytes temp;delta(temp,n>>7);temp.back()|=128;
        out.insert(out.end(),temp.begin(),temp.end());
    }
    out.push_back(uint8_t(n&127));
}
struct Session {
    bool light;
    Instance device;
    struct Msg {U tick,status,a,b;};
    std::vector<Msg> messages;
    explicit Session(const Module& m):light(m.api->lane_count==5),device(m,48000) {}
    void set(U lane,U param,float value) {
        check(device.api.set(device.data,lane,param,value)==AY_OK,"invalid demo parameter");
    }
    void envelope(U lane,U speed,std::initializer_list<int> values) {
        set(lane,120,float(values.size()));set(lane,121,float(speed));set(lane,122,0);
        U n=0;for(auto val:values)set(lane,144+n++,float(val));
    }
    void setup() {
        U presets[2][10]={{1,2,6,9,15},{4,2,3,3,6,7,9,9,9,11}};
        for(U i=0;i<device.api.lane_count;i++)
            check(device.api.patch(device.data,i,presets[light?0:1][i])==AY_OK,"missing demo patch");
        set(AY_GLOBAL,1,light?.89f:1.f);
        if(light) {
            envelope(0,20,{15,13,12,10,9,9,8,7});
            set(0,160,2);set(0,161,1);set(0,162,1);set(0,163,0);
            set(0,13,12);set(1,13,10);set(1,4,0);
            envelope(1,34,{15,11,8,5});
            set(3,5,0);set(3,13,10);set(3,16,16);
            envelope(3,80,{15,11,7,4,2,1,0});
            set(4,24,12);set(4,25,11);set(4,26,13);
        } else {
            // Alternating bells on opposite sides, centred brass and bass.
            set(2,9,0);set(3,9,2);set(4,9,2);set(AY_GLOBAL,4,3);
            set(0,7,2);set(4,7,1);
            // Let the bell carriers fully release inside the export tail.
            for(U lane:{2,3})for(U op:{1,3})set(lane,20+op*16+7,9);
            for(U op:{1,2,3})set(0,20+op*16+3,27);
            envelope(0,23,{15,14,12,11,10,10});
            for(U i=6;i<9;i++) {
                set(i,13,i==8?10:12);
                envelope(i,36,{15,10,7,3,2});
            }
            set(9,13,15);set(9,15,0);
            envelope(9,62,{15,12,8,5,3,2,1,0});
        }
    }
    void note(U lane,int midi,int velocity,U tick,U gate) {
        check(midi>=0 && midi<=127 && velocity>=1 && velocity<=127,"cue note out of range");
        messages.push_back({tick,0x90+lane,U(midi),U(velocity)});
        messages.push_back({tick+gate,0x80+lane,U(midi),0});
    }
    void bend(U lane,U tick,U duration) {
        for(U j=0;j<=12;j++) {
            U x=8192*j/12;
            messages.push_back({tick+duration*j/12,0xe0+lane,x&127,x>>7});
        }
    }
    void compose() {
        // 480 PPQ, 150 BPM, eight 4/4 bars. Negative numbers hold a gate.
        constexpr int hook[8][16]={
            {76,-1,79,83,-1,-1,81,79,76,-1,71,74,-1,76,-1,0},
            {79,-1,-1,76,74,-1,72,71,-1,-1,67,71,72,-1,-1,0},
            {69,-1,72,76,-1,79,-1,76,83,-1,81,79,76,-1,-1,0},
            {78,-1,75,71,-1,78,79,78,75,-1,-1,71,75,78,83,0},
            {88,-1,83,79,-1,-1,81,83,86,-1,83,79,-1,76,-1,0},
            {84,-1,-1,83,79,-1,76,74,-1,72,76,79,83,-1,-1,0},
            {81,-1,79,76,-1,72,-1,69,71,-1,75,78,-1,83,81,78},
            {79,-1,76,71,-1,67,71,74,76,-1,-1,-1,-1,-1,-1,0}
        };
        // Bass root, then four notes for the upper broken chord.
        constexpr int voicing[][5]={
            {40,59,64,67,74},{36,55,60,64,71},{33,52,57,60,67},{35,54,59,63,69},
            {40,59,64,67,74},{36,55,60,64,71},{33,52,57,60,67},{40,59,64,67,76}
        };
        constexpr U order[]={1,3,2,4,3,2,1,2};
        for(U bar=0;bar<8;++bar) for(U step=0;step<16;++step) {
            if(bar==7 && step>=9)continue;
            U row=bar==6 && step>=8?3:bar;
            auto& v=voicing[row];
            U tick=(bar*16+step)*120+(step%2?7:0);
            bool finale=bar==7 && step==8;
            auto melody=hook[bar][step];
            if(melody>0) {
                U n=1;
                while(step+n<16 && hook[bar][step+n]==-1)++n;
                auto gate=n*120-(n>1?24:29);
                if((bar==0 || bar==3 || bar==4 || finale) && (step==0 || finale))bend(0,tick,45);
                note(0,melody,step%4?95:111,tick,gate);
            }
            if(step%8==0 || step%8==3 || step%8==6 || (step==15 && bar%2)) {
                auto bass=v[0]+(step%8==3?12:step%8==6?7:step==15?11:0);
                note(light?2:1,bass,step%8?102:118,tick,finale?715:(step%8==6 || step==15)?96:258);
            }
            if(light) {
                if(step%2==0 || (bar>2 && step%4==3))
                    note(1,v[order[(step/2+bar)%8]]+(step%2?12:0),step%4?91:74,tick,finale?460:91);
                if(step%2==0 || (bar%2 && step>=13)) {
                    int hit=step%8==4?56:61;
                    note(3,hit,hit==56?120:step%4?74:41,tick,67);
                }
                if(step%8==4)note(4,38,127,tick,119);
                else if(step==0 || step==8 || step==6 || (step==11 && bar%2==0))
                    note(4,36,127,tick,step==11?97:166);
                else if((bar==3 || bar==6) && step>=13) note(4,40,120,tick,100);
            } else {
                if(step%4==2 || finale) {
                    note(2,v[2]+12,77,tick,finale?540:194);
                    note(3,v[3],78,tick+10,finale?530:185);
                }
                if(step%8==0 || step%8==5)note(4,v[1],step%8?51:66,tick+8,finale?601:181);
                if(step==0 || step==8 || step==6 || (step==11 && bar%2==0))
                    note(5,60,127,tick,192);
                if(step%2 || finale)note(6,v[order[(step/2+bar)%8]]+12,65,tick,92);
                if(step%4==2 || finale)note(7,v[4],69,tick,98);
                if(step%8==4 || (bar==3 && step>=13))note(8,56,95,tick,84);
                if(step%2==0 || (bar%2 && step>=13))
                    note(9,60,step%8==4?125:step%4?49:29,tick,step%8==4?126:62);
            }
        }
    }
    Bytes midi() {
        std::stable_sort(messages.begin(),messages.end(),[](auto a,auto b){return a.tick<b.tick;});
        Bytes t{0,0xff,0x51,3,0x06,0x1a,0x80,0,0xff,0x58,4,4,2,24,8}; // 400000 us
        U pos=0;
        for(auto e:messages) {
            delta(t,e.tick-pos);pos=e.tick;
            t.insert(t.end(),{uint8_t(e.status),uint8_t(e.a),uint8_t(e.b)});
        }
        check(pos<=15360,"cue exceeds eight bars");
        delta(t,15360-pos);t.insert(t.end(),{0xff,0x2f,0});
        Bytes out{'M','T','h','d',0,0,0,6,0,0,0,1,1,224,'M','T','r','k'};
        big(out,U(t.size()),4);out.insert(out.end(),t.begin(),t.end());
        return out;
    }
};
}
int main(int argc,char** argv) try {
    ay::check(argc==4,"usage: ay-demo /path/Name.ayplug trusted-sha new-basename");
    ay::Module m(argv[1],argv[2]);
    Session session(m);session.setup();session.compose();
    auto midi=session.midi();
    auto song=ay::readMidi(midi,*m.api);
    std::cout << "Voice steals: " << song.steals << " · channel mask: " << song.lanes << " · frames: " << song.frames << "\n";
    ay::check(song.lanes==(1u<<m.api->lane_count)-1 && song.steals==0 &&
              song.ignored==0 && song.frames==638400,"unexpected demo gates");
    auto base=std::string(argv[3]);
    send(base+".mid",midi);
    send(base+".aypreset",session.device.save());
    std::cout<<m.api->name<<" Split Cartridge: "<<song.strikes<<" notes, 8 bars, 150 BPM\n";
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
