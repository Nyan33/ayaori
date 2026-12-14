/* SPDX-License-Identifier: GPL-3.0-only
 * Optional UI extension 1 of AyPlug ABI 2. C calling convention, 64-bit.
 * The DSP and the editor live in separate modules. No C++ or GUI types cross
 * this boundary. Discovery, consent, fingerprinting and unload are host work.
 * Unknown ABI => NULL. Return 1 on success / 0 on failure except byte counts.
 */
#ifndef AYAORI_AYEDITOR_H
#define AYAORI_AYEDITOR_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define AY_EDITOR_ABI_V1 1u
#define AY_METER_MAX_V1 256u
enum AyGestureV1 { AY_EDIT_BEGIN=1, AY_EDIT_SET=2, AY_EDIT_END=3, AY_EDIT_CANCEL=4 };

/* Optional symbol "ayaori_keys_v1" in the approved DSP. An inclusive
 * run of silent performance notes. Keep their MIDI numbers unchanged
 * during bulk transpose/scale edits; they remain ordinary timed notes.
 * 0 <= first <= last <= 127. */
typedef struct AyKeysV1 {
    uint32_t abi, size, first, last;
} AyKeysV1;
typedef const AyKeysV1* (*AyKeysEntryV1)(uint32_t abi);

/* Optional symbol "ayaori_telemetry_v1" in the DSP. Query off the audio
 * thread. Capture from the processing thread immediately after process(),
 * never concurrently with process/set/reset/load/destroy. No allocations,
 * locks or host callbacks. 0 => snapshot unavailable; otherwise exactly bytes.
 * Publish by value via bounded queues or atomics, never the source instance. */
typedef struct AyTelemetryV1 {
    uint32_t abi, size, bytes, reserved;
    const char* id;
    uint32_t (*capture)(const void* instance, uint8_t* out, uint32_t capacity);
} AyTelemetryV1;
typedef const AyTelemetryV1* (*AyTelemetryEntryV1)(uint32_t abi);

/* UI thread only. No reentrant close/destroy on a callback stack. Callbacks
 * and context live through destroy; asset is valid only during create.
 * edit: BEGIN(old), SET(new)*, END(final) / CANCEL(old), one gesture at a time.
 * The host owns the patch and undo; read returns the host's current value.
 * preview: nonzero editor-local id, velocity (0,1] starts / 0 releases. Host
 * maps to fresh, collision-free note IDs, and cleans up THIS preview on close.
 * meters returns the latest complete opaque snapshot (byte count), or 0
 * while stopped/missing. The host must not manufacture guitar-specific data.
 */
typedef struct AyEditorHostV1 {
    uint32_t abi, size;
    void* context;
    int32_t (*read)(void* context, uint32_t param, float* value);
    int32_t (*edit)(void* context, uint32_t gesture, uint32_t param, float value);
    int32_t (*preview)(void* context, uint32_t id, uint32_t midi, float velocity);
    uint32_t (*meters)(void* context, uint8_t* out, uint32_t capacity);
    const uint8_t* asset;
    uint32_t assetBytes, reserved;
} AyEditorHostV1;

/* Symbol "ayaori_editor_v1" in an independently approved companion.
 * create doesn't show. show raises/focuses an existing window. Native close
 * only hides it, doesn't destroy the handle or the DSP. close is idempotent.
 * Call destroy() with a live UI loop and callbacks BEFORE companion unload. */
typedef struct AyEditorV1 {
    uint32_t abi, size, meterBytes, reserved;
    const char* id;
    void* (*create)(const AyEditorHostV1* host);
    int32_t (*show)(void* handle);
    int32_t (*visible)(const void* handle);
    void (*close)(void* handle);
    void (*destroy)(void* handle);
} AyEditorV1;
typedef const AyEditorV1* (*AyEditorEntryV1)(uint32_t abi);

#ifdef __cplusplus
}
#endif
#endif
