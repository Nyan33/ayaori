// SPDX-License-Identifier: GPL-3.0-only
#include "host.hpp"
#include "reference/io.hpp" // bounded file reader and SHA-256
#include <cstring>

namespace ayaori::sdk {
namespace {
using ay::check;
void validate(const AyPluginV2* api,const Metadata& meta) {
    check(api && api->abi==AY_ABI_V2 && api->size==sizeof(AyPluginV2) &&
          !api->reserved && api->id && api->name && api->vendor && api->version,
          "ABI 2 descriptor mismatch");
    check(api->id==meta.id && api->name==meta.name && api->vendor==meta.vendor &&
          api->version==meta.version && api->inputs==meta.inputs && api->outputs==meta.outputs &&
          api->role==(meta.role=="effect"?AY_EFFECT_V2:AY_INSTRUMENT_V2),"manifest mismatch");
    check(api->create && api->destroy && api->reset && api->process &&
          api->get && api->set && api->save && api->load,"missing callback");
    check(!(api->flags&~uint32_t(AY_MIDI_V2|AY_GLIDE_V2|AY_MEDIA_V2)) &&
          bool(api->flags&AY_MIDI_V2)==meta.midi &&
          (!(api->flags&AY_GLIDE_V2)||meta.midi) &&
          bool(api->flags&AY_MEDIA_V2)==bool(api->bind),"invalid feature flags");
    check(api->parameter_count<=AY_MAX_PARAMS &&
          (!api->parameter_count || api->parameters),"invalid parameter count");
    for(uint32_t i=0;i<api->parameter_count;++i) {
        const auto& p=api->parameters[i];
        check(p.id && !p.lanes && p.name && *p.name && p.group &&
              !(p.flags&~uint32_t(AY_AUTOMATE|AY_DISCRETE)) &&
              std::isfinite(p.minimum) && std::isfinite(p.maximum) && p.minimum<=p.maximum &&
              ay_value_v2(&p,p.minimum) && ay_value_v2(&p,p.maximum) && ay_value_v2(&p,p.initial),
              "bad parameter descriptor");
        check(ay_index_v2(api->parameters,i,p.id)==i,"duplicate parameter ID");
        if(p.labels) {
            std::string_view labels(p.labels);
            check((p.flags&AY_DISCRETE) && !labels.empty() && labels.size()<=4096 &&
                  labels.front()!='|' && labels.back()!='|' && labels.find("||")==labels.npos &&
                  double(p.maximum)-p.minimum==double(std::count(labels.begin(),labels.end(),'|')),
                  "invalid discrete labels");
        }
    }
}
}
struct Loaded {
    Metadata meta;
    const AyPluginV2* api=nullptr;
    const AyTelemetryV1* telemetry=nullptr;
    const AyKeysV1* keys=nullptr;
#ifdef _WIN32
    HMODULE handle=nullptr;
    ~Loaded(){if(handle)FreeLibrary(handle);}
#else
    void* handle=nullptr;
    ~Loaded(){if(handle)dlclose(handle);}
#endif
};

Module::Module(const TrustedBuild& consent) {
    check(consent.expected_sha256.size()==64,"an independent trusted SHA-256 is required");
    auto result=inspect(consent.package);
    if(result.status!=Status::ok)throw std::runtime_error(std::string(reason(result.status)));
    check(result.meta.sha256==consent.expected_sha256,"metadata differs from trusted pin");
    auto file=consent.package/result.meta.module;
    check(ay::digest(ay::readBounded(file,32u*1024u*1024u))==consent.expected_sha256,
          "binary differs from trusted pin");
    // Code may run as soon as the OS opens the module. Never call this from
    // discovery, and never let another writer mutate the trusted build directory.
    auto next=std::make_shared<Loaded>();
    next->meta=std::move(result.meta);
#ifdef _WIN32
    next->handle=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    auto entry=next->handle?reinterpret_cast<AyEntryV2>(GetProcAddress(next->handle,"ayaori_plugin_v2")):nullptr;
#else
    next->handle=dlopen(file.c_str(),RTLD_NOW|RTLD_LOCAL);
    auto entry=next->handle?reinterpret_cast<AyEntryV2>(dlsym(next->handle,"ayaori_plugin_v2")):nullptr;
#endif
    check(entry && !entry(0) && !entry(1) && !entry(3),"not an ABI 2 module");
    next->api=entry(AY_ABI_V2);
    validate(next->api,next->meta);
    // Optional capabilities come from that same approved binary, not a second
    // dependency named by a project. No additional library opens here.
#ifdef _WIN32
    auto symbol=[&](const char* name){return GetProcAddress(next->handle,name);};
#else
    auto symbol=[&](const char* name){return dlsym(next->handle,name);};
#endif
    if(auto get=reinterpret_cast<AyTelemetryEntryV1>(symbol("ayaori_telemetry_v1"))){
        const auto* t=get(AY_EDITOR_ABI_V1);
        if(t && t->abi==AY_EDITOR_ABI_V1 && t->size==sizeof(*t) && t->bytes && t->bytes<=AY_METER_MAX_V1 &&
           !t->reserved && t->id && t->id==next->meta.id && t->capture)next->telemetry=t;
    }
    if(auto get=reinterpret_cast<AyKeysEntryV1>(symbol("ayaori_keys_v1"))){
        const auto* k=get(AY_EDITOR_ABI_V1);
        if(next->meta.midi && k && k->abi==AY_EDITOR_ABI_V1 && k->size==sizeof(*k) && k->first<=k->last && k->last<=127)next->keys=k;
    }
    code=std::move(next);
}
const AyTelemetryV1* Module::telemetry() const noexcept {return code->telemetry;}
const AyKeysV1* Instance::keys() const noexcept {return code->keys;}
const AyKeysV1* Module::keys() const noexcept {return code->keys;}
uint32_t Instance::capture(std::span<uint8_t> out) const noexcept {
    const auto* t=code->telemetry;
    return t && out.size()>=t->bytes && t->capture(data,out.data(),t->bytes)==t->bytes ? t->bytes:0;
}
const Metadata& Module::metadata() const noexcept {return code->meta;}
const AyPluginV2& Module::api() const noexcept {return *code->api;}
Instance::Instance(const Module& mod,uint32_t rate):sample_rate(rate),code(mod.code) {
    check(rate>=8000 && rate<=192000,"unsupported sample rate");
    data=api().create(rate);
    check(data!=nullptr,"instance creation failed");
}
Instance::~Instance(){api().destroy(data);}
const AyPluginV2& Instance::api() const noexcept {return *code->api;}
float Instance::get(uint32_t id) const {
    auto i=ay_index_v2(api().parameters,api().parameter_count,id);
    float v=0;
    check(i<api().parameter_count && api().get(data,id,&v)==AY_OK &&
          ay_value_v2(api().parameters+i,v),"get failed");
    return v;
}
bool Instance::set(uint32_t id,float v) {
    auto i=ay_index_v2(api().parameters,api().parameter_count,id);
    return i<api().parameter_count && ay_value_v2(api().parameters+i,v) && api().set(data,id,v)==AY_OK;
}
State Instance::save() const {
    auto size=api().save(data,nullptr,0);
    check(size && size<=AY_MAX_STATE,"state exceeds the small-state limit");
    State bytes(size);
    check(api().save(data,bytes.data(),size)==size,"save failed");
    return bytes;
}
bool Instance::load(std::span<const uint8_t> bytes) {
    return !bytes.empty() && bytes.size()<=AY_MAX_STATE && api().load(data,bytes.data(),uint32_t(bytes.size()))==AY_OK;
}
void Instance::reset() noexcept {api().reset(data);}
int32_t Instance::process(const AyBlockV2& b) noexcept {
    if(!ay_validate_block_v2(&api(),&b))return ay_silence_v2(&b,AY_INVALID);
    int32_t result=api().process(data,&b);
    if(result!=AY_OK)return ay_silence_v2(&b,result);
    for(uint32_t i=0;i<b.frames*2;++i)if(!std::isfinite(b.output[i])){
        reset();return ay_silence_v2(&b,AY_INVALID);
    }
    return AY_OK;
}
} // namespace ayaori::sdk
