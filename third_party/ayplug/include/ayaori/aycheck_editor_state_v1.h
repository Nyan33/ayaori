/* SPDX-License-Identifier: GPL-3.0-only
 * Structural checks only, on live UI-thread objects in an approved host.
 * Neither state validation nor a substitute for rechecking before commit. */
#ifndef AYAORI_AYCHECK_EDITOR_STATE_V1_H
#define AYAORI_AYCHECK_EDITOR_STATE_V1_H
#include "ay_editor_state_v1.h"
#include <string.h>

static inline int ay_valid_state_service_v1(const AyEditorStateV1* s) {
    return s && s->abi==AY_EDITOR_STATE_ABI_V1 && s->size>=sizeof(*s) && s->read && s->apply;
}
static inline int ay_valid_patch_v1(const uint8_t* data,uint32_t bytes) {
    return data && bytes && bytes<=AY_MAX_STATE;
}
/* The current stamp and patch must come from the host, never the caller. */
static inline int ay_state_matches_v1(const AyStateStampV1* current,
                                      const uint8_t* patch,uint32_t size,
                                      const AyStateStampV1* expected,
                                      const uint8_t* data,uint32_t bytes) {
    return current && expected && current->instance && current->revision &&
           current->instance==expected->instance && current->revision==expected->revision &&
           size==bytes && ay_valid_patch_v1(patch,size) && data && !memcmp(patch,data,size);
}
#endif
