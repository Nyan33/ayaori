// SPDX-License-Identifier: GPL-3.0-only
#include "audio.hpp"
#include "source.hpp"
#include <chrono>
#include <cstdlib>
#include <atomic>

#if defined(__GLIBC__) && defined(__linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(AY_NO_INTERPOSE)
#define AY_COUNT_ALLOC 1
static thread_local bool counting;
static thread_local unsigned changes;
extern "C" {
void* __libc_malloc(size_t);
void* __libc_calloc(size_t,size_t);
void* __libc_realloc(void*,size_t);
void __libc_free(void*);
void* malloc(size_t n) noexcept {if(counting) ++changes;return __libc_malloc(n);}
void* calloc(size_t n,size_t size) noexcept {if(counting) ++changes;return __libc_calloc(n,size);}
void* realloc(void* p,size_t n) noexcept {if(counting) ++changes;return __libc_realloc(p,n);}
void free(void* p) noexcept {if(counting && p) ++changes;__libc_free(p);}
}
#endif
using namespace qa;
static void test(const Module& m) {
    auto& api=*m.api;
    for(U rate:{8000,44100,48000,96000,192000}) {
        Instance d(m,rate);
        Events score;
        for(U i=0;i<api.lane_count;i++) score.push_back(on(i,float(53+i),i,i+1,.75f));
        score.push_back(edit(AY_GLOBAL,1,.6f,127));
        score.push_back(glide(0,255,1705,76));
        score.push_back(off(1,256,2));
        score.push_back(on(1,59,256,500));
        score.push_back({4577,AY_PANIC,AY_GLOBAL,0,0,0,0,0});
        auto expected=render(d,5000,score);
        for(auto blocks:{std::vector<U>{1},{64},{128},{3,5,127,254,1,13}}) {
            set(d,AY_GLOBAL,1,.78f);
            check(expected==render(d,5000,score,blocks),"output depends on partition");
        }
        check(rms(expected,4577)==0,"panic tail");
    }
    Instance d(m,48000);
    float block[512]{};
    auto before=d.save();
    AyEvent bad[2]{edit(AY_GLOBAL,1,0,1),on(0,60,0)};
    check(api.render(d.data,block,256,bad,2)==AY_INVALID && before==d.save(),"partial batch edit");
    bad[1].frame=256;check(api.render(d.data,block,256,bad,2)==AY_INVALID,"block end is exclusive");
    check(api.render(d.data,block,257,nullptr,0)==AY_INVALID &&
          api.render(d.data,block,256,bad,257)==AY_INVALID &&
          api.render(d.data,block,256,nullptr,1)==AY_INVALID,"invalid bounds");
    if(api.lane_count==10) {
        AyEvent flood[256]{};
        for(auto& e:flood) e=reg(0x2a,65);
        int rc=0;
        for(int i=0;i<6 && rc==AY_OK;i++) rc=api.render(d.data,block,1,flood,256);
        check(rc==AY_BUSY && !block[0] && !block[1],"overflow was not bounded");
        check(api.render(d.data,block,256,nullptr,0)==AY_OK,"recovery");
        for(float x:block) check(x==0,"overflow leaked sound");
    }
    Score score;
    for(U lane=0;lane<api.lane_count;lane++) {
        U id=score.note(lane,float(48+lane),.78f,0,45000);
        if(api.lanes[lane].flags&AY_PITCH) score.glide(lane,id,72,8000,36000);
    }
    NativeSource instrument(m,48000,std::move(score));
#ifdef AY_COUNT_ALLOC
    // Prove interposition catches allocation + deletion inside the loaded DSO.
    counting=true;
    auto* testInstance=api.create(48000);
    api.destroy(testInstance);
    counting=false;
    check(changes>=2,"heap tripwire not active");
    changes=0;
#endif
    double sum=0;
    auto t0=std::chrono::steady_clock::now();
    for(U repeat=0;repeat<2;repeat++) {
#ifdef AY_COUNT_ALLOC
        counting=true;
#endif
        instrument.restart();
        int32_t rc=0;
        for(U i=0;i<375;++i) {
            rc=instrument.render(block,128);
            if(rc!=AY_OK) break;
            sum+=std::abs(block[8]);
        }
#ifdef AY_COUNT_ALLOC
        counting=false;
        check(changes==0,"allocation or release in render/reset");
#endif
        check(rc==AY_OK,"render status");
    }
    check(sum>0,"silent benchmark");
    auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    std::cout<<api.name<<" 5 sample rates, 5 block patterns; 2 s polyphonic render in "<<seconds<<" s";
#ifdef AY_COUNT_ALLOC
    std::cout<<"; glibc allocation/free calls in callback: "<<changes;
#else
    std::cout<<"; heap instrumentation unavailable";
#endif
    std::cout<<'\n';
}
int main(int argc,char** argv){return run(argc,argv,test);}
