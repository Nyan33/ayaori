/* SPDX-License-Identifier: GPL-3.0-only
 * Ayaori Native Instrument ABI. Include from C11 or C++20. No STL or Qt here. */
#ifndef AYAORI_AYPLUG_H
#define AYAORI_AYPLUG_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#if defined(_WIN32) && defined(AY_BUILD_PLUGIN)
# define AY_EXPORT __declspec(dllexport)
#elif defined(__GNUC__) && defined(AY_BUILD_PLUGIN)
# define AY_EXPORT __attribute__((visibility("default")))
#else
# define AY_EXPORT
#endif

#define AY_ABI_VERSION 1u
#define AY_MAX_BLOCK 256u
#define AY_MAX_EVENTS 256u
#define AY_MAX_LANES 16u
#define AY_MAX_PARAMS 192u
#define AY_MAX_STATE 131072u
#define AY_GLOBAL UINT32_MAX

enum AyKind { AY_ON=1, AY_OFF, AY_GLIDE, AY_PARAMETER, AY_WRITE, AY_PANIC };
enum AyLaneFlags { AY_PITCH=1, AY_SAMPLE=2 };
enum AyParamFlags { AY_DISCRETE=1, AY_AUTOMATE=2, AY_MACRO=4 };
enum AyResult { AY_OK=0, AY_INVALID=-1, AY_BUSY=-2, AY_UNSUPPORTED=-3 };

typedef struct AyEvent {
    uint32_t frame;       /* [0, block_frames), sorted; ties preserve input order */
    uint32_t kind;
    uint32_t lane;        /* hardware channel, zero based, or AY_GLOBAL */
    uint32_t id;          /* nonzero placement voice ID; param ID; register address */
    uint32_t duration;    /* AY_GLIDE: strictly positive frames */
    float value;          /* MIDI pitch/target, plain param units, register byte */
    float velocity;       /* AY_ON: (0, 1] */
    uint32_t reserved;    /* zero */
} AyEvent;

typedef struct AyLane {
    const char* name;
    uint32_t flags;
    uint32_t reserved;
} AyLane;

typedef struct AyParam {
    uint32_t id;          /* stable across builds of a given module */
    uint32_t lanes;       /* mask, zero means global */
    uint32_t flags;
    float minimum, maximum, initial;
    const char* name;
    const char* group;
    const char* labels;   /* optional, | separated from minimum */
} AyParam;

typedef struct AyPatch {
    uint32_t id, lanes;   /* instrument preset scoped to a hardware lane */
    const char* name;
} AyPatch;

typedef struct AyApi {
    uint32_t abi, size;
    const char* id;       /* immutable instrument identifier */
    const char* name;
    uint32_t lane_count, param_count, patch_count, max_sample_bytes;
    const AyLane* lanes;
    const AyParam* params;
    const AyPatch* patches;
    void* (*create)(uint32_t sample_rate);
    void (*destroy)(void*);
    void (*reset)(void*);
    int32_t (*render)(void*, float* stereo, uint32_t frames,
                      const AyEvent* events, uint32_t event_count);
    int32_t (*get)(const void*, uint32_t lane, uint32_t id, float* value);
    int32_t (*set)(void*, uint32_t lane, uint32_t id, float value);
    int32_t (*patch)(void*, uint32_t lane, uint32_t id);
    int32_t (*sample)(void*, const uint8_t* bytes, uint32_t length);
    uint32_t (*save)(const void*, uint8_t* data, uint32_t capacity);
    int32_t (*load)(void*, const uint8_t* data, uint32_t length);
} AyApi;

typedef const AyApi* (*AyEntry)(uint32_t requested_abi);
AY_EXPORT const AyApi* ayaori_plugin(uint32_t requested_abi);

#ifdef __cplusplus
}
#endif
#endif
