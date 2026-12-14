/* SPDX-License-Identifier: GPL-3.0-only
 * Native AyPlug ABI 2, 64-bit platform C calling convention. This reuses the
 * event and parameter wire types, not ABI 1's instrument-only entry table. */
#ifndef AYAORI_AYPLUG_V2_H
#define AYAORI_AYPLUG_V2_H
#include "ayplug.h"

#if defined(_WIN32) && defined(AY_BUILD_V2)
# define AY_V2_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) && defined(AY_BUILD_V2)
# define AY_V2_EXPORT __attribute__((visibility("default")))
#else
# define AY_V2_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define AY_ABI_V2 2u
#define AY_MAX_MEDIA_V2 (384u*1024u*1024u)
enum AyRoleV2 { AY_INSTRUMENT_V2=1, AY_EFFECT_V2=2 };
enum AyFeaturesV2 {
    AY_MIDI_V2=1,     /* AY_ON/OFF, zero based MIDI channel in lane */
    AY_GLIDE_V2=2,    /* AY_GLIDE: absolute target pitch by placement id */
    AY_MEDIA_V2=4     /* one immutable media bank via bind */
};

typedef struct AyMediaV2 {
    uint32_t size, reserved;
    uint64_t bytes;
    const uint8_t* data;  /* host retains until next successful bind or destroy */
    uint8_t sha256[32];   /* digest of exactly 'bytes' bytes, not a path */
} AyMediaV2;

typedef struct AyBlockV2 {
    uint32_t size, frames;    /* sizeof(AyBlockV2), 1..AY_MAX_BLOCK */
    uint64_t position;        /* absolute sample of first frame */
    const float* input;       /* effect: read-only stereo; instrument: NULL */
    float* output;            /* distinct stereo interleaved float, overwrite */
    const AyEvent* events;    /* sorted; before sample at zero-based frame */
    uint32_t count, reserved; /* 0..AY_MAX_EVENTS, reserved must be zero */
} AyBlockV2;

typedef struct AyPluginV2 {
    uint32_t abi, size, role, flags;
    uint32_t inputs, outputs, parameter_count, reserved;
    const char *id, *name, *vendor, *version;
    const AyParam* parameters; /* stable IDs; lanes=0, AY_GLOBAL events */
    void* (*create)(uint32_t sample_rate); /* 8000..192000, NULL on failure */
    void (*destroy)(void*);
    /* Only these two callbacks run on the audio thread. No allocation, I/O,
       blocking, locks, UI, destruction of owned resources or exceptions. */
    void (*reset)(void*);     /* clear tails and voices; preserve patch/bank */
    int32_t (*process)(void*,const AyBlockV2*);
    /* Exclusive control/worker thread. Failure must not mutate the instance. */
    int32_t (*get)(const void*,uint32_t id,float* value);
    int32_t (*set)(void*,uint32_t id,float value);
    uint32_t (*save)(const void*,uint8_t* data,uint32_t capacity);
    int32_t (*load)(void*,const uint8_t* data,uint32_t length);
    int32_t (*bind)(void*,const AyMediaV2* bank); /* optional; NULL detaches */
} AyPluginV2;

/* Return NULL for any request other than AY_ABI_V2. Never cast an AyApi.
   Keep the descriptor and its pointed-to data immutable until unload. */
typedef const AyPluginV2* (*AyEntryV2)(uint32_t requested_abi);
AY_V2_EXPORT const AyPluginV2* ayaori_plugin_v2(uint32_t requested_abi);

#ifdef __cplusplus
}
#endif
#endif
