// SPDX-License-Identifier: GPL-3.0-only
#include "check.hpp"
#include <cstdlib>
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
using namespace tests;
namespace {
void exercise(const Module& reed,const Module& trim) {
    Instance r(reed,48000),t(trim,48000);
    float in[2*AY_MAX_BLOCK]{},out[2*AY_MAX_BLOCK]{};
    auto before=t.save();
    AyEvent batch[2]{automate(1,3001,.25f),automate(0,3002,.5f)};
    AyBlockV2 b{sizeof(b),256,0,in,out,batch,2,0};
    auto invalid=[&]{
        std::fill_n(out,512,1.f);
        check(t.process(b)==AY_INVALID && t.save()==before,"partial batch mutation");
        check(std::all_of(out,out+512,[](float x){return x==0;}),"missing failure silence");
    };
    invalid();
    batch[1].frame=256;invalid();
    batch[1]=automate(14,3003,.5f);invalid();
    batch[1]=automate(14,3001,NAN);invalid();
    batch[1]=automate(23,3002,.5f);batch[1].reserved=1;invalid();batch[1].reserved=0;
    b.count=257;invalid();b.count=2;
    b.events=nullptr;invalid();b.events=batch;
    b.position=UINT64_MAX;invalid();b.position=0;
    b.input=nullptr;invalid();b.input=in;
    in[455]=INFINITY;invalid();in[455]=0;
    b.frames=257;check(t.process(b)==AY_INVALID,"block too long");b.frames=256;
    b.input=out+1;out[1]=3;check(t.process(b)==AY_INVALID&&out[1]==3,"overlap overwrote input");
    b.input=in;
    check(r.process(b)==AY_INVALID,"instrument accepted input");
    // Run the exported function directly as well: the SDK checks are not a host-only crutch.
    auto& api=trim.api();
    void* opaque=api.create(48000);
    check(opaque!=nullptr,"direct create");
    batch[1].frame=256;
    check(api.process(opaque,&b)==AY_INVALID,"module failed to reject invalid event");
    float gain=0;check(api.get(opaque,3001,&gain)==AY_OK && gain==1,"module partial mutation");
    api.destroy(opaque);

    auto notes=score();
    for(uint32_t i=0;i<8;i++) notes.push_back({1,AY_ON,0,500+i,0,53.f+i,.5f,0});
    Events edits;
    for(uint32_t i=0;i<256;i++)edits.push_back(automate(i,3001,.75f));
    Chain c(r,t,std::move(notes),std::move(edits));
#ifdef AY_COUNT_ALLOC
    for(auto plugin:{&reed.api(),&trim.api()}){
        changes=0;counting=true;
        auto* test=plugin->create(48000);plugin->destroy(test);
        counting=false;check(test && changes>=2,"heap tripwire inactive inside DSO");
    }
    changes=0;counting=true;
#endif
    float total=0;int error=0;
    for(int repeat=0;repeat<24;repeat++){
        c.restart();
        for(int i=0;i<24;i++){
            error|=c.render(out,256);
            total+=std::abs(out[128]);
        }
    }
#ifdef AY_COUNT_ALLOC
    counting=false;
    check(changes==0,"allocation or release from process/reset");
    std::cout<<"Heap tripwire active for both modules: "<<changes<<" malloc/calloc/realloc/free calls in 576 blocks\n";
#else
    std::cout<<"No heap interposition on this build\n";
#endif
    check(!error && total>0,"invalid RT output");
}
}
int main(int argc,char** argv){return run(argc,argv,exercise);}
