/* SPDX-License-Identifier: GPL-3.0-only
 * Ayaori SDK 2.2: opt-in whole-patch transactions for a trusted companion.
 * Independent of editor media v1. UI/control only; never call from audio.
 * There are no filesystem, module-loading or live DSP handles here.
 */
#ifndef AYAORI_AY_EDITOR_STATE_V1_H
#define AYAORI_AY_EDITOR_STATE_V1_H

#include "ayeditor.h"
#include "ayplug.h" /* AY_MAX_STATE */

#ifdef __cplusplus
extern "C" {
#endif

#define AY_EDITOR_STATE_ABI_V1 1u
#define AY_EDITOR_STATE_SYMBOL_V1 "ayaori_editor_state_v1"

/* Both tokens are nonzero. Never reuse a stamp after undo/redo, a normal
 * parameter edit, a media change, project reload or instance replacement. */
typedef struct AyStateStampV1 {
    uint64_t instance;
    uint64_t revision;
} AyStateStampV1;

/* Snapshot the host's current committed processor state. Supply stamp and
 * either (NULL,0) for size or a caller-owned buffer of at most AY_MAX_STATE.
 * Return the complete byte count (1..AY_MAX_STATE), or 0 without partial
 * output. Use the stamp returned with the bytes, not a prior size request. */
typedef uint32_t (*AyReadStateV1)(void* user, AyStateStampV1* stamp,
                                  uint8_t* dst, uint32_t capacity);

/* Compare both the stamp and every expected byte with the host's current
 * state, then validate a private replacement copy in a fresh instance of
 * the same approved processor. Recheck before publishing. One changed
 * patch = one undo step. Return 1 on commit or exact no-op, otherwise 0.
 * A rejection must not change the live patch, revision or undo history.
 * All pointers are borrowed for this call only; both lengths are in
 * 1..AY_MAX_STATE. Reject overlapping transactions and active gestures. */
typedef int32_t (*AyApplyStateV1)(void* user, const AyStateStampV1* stamp,
                                  const uint8_t* expected, uint32_t expected_bytes,
                                  const uint8_t* replacement, uint32_t replacement_bytes);

typedef struct AyEditorStateV1 {
    uint32_t abi;
    uint32_t size;
    void* context;
    AyReadStateV1 read;
    AyApplyStateV1 apply;
} AyEditorStateV1;

/* An optional factory in the separately approved editor, in place of
 * create only. The same companion's AyEditorV1 owns the returned handle.
 * Host services remain live through destroy; never destroy on a callback. */
typedef void* (*AyCreateStateEditorV1)(const AyEditorHostV1* editor,
                                       const AyEditorStateV1* service);

#ifdef __cplusplus
}
#endif
#endif
