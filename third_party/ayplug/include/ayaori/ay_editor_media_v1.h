/* SPDX-License-Identifier: GPL-3.0-only
 * Ayaori SDK 2.2: an optional editor service for indexed media.
 * Interoperability target: Ivory Cart 1.0, editor media factory v1.
 * Independently specified SDK bindings; see ORIGIN.md and CONTRACT.md.
 * No member is added to the processor or to the base editor interface.
 */
#ifndef AYAORI_AY_EDITOR_MEDIA_V1_H
#define AYAORI_AY_EDITOR_MEDIA_V1_H

#include "ayeditor.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AY_EDITOR_MEDIA_ABI_V1 1u
#define AY_EDITOR_MEDIA_SYMBOL_V1 "ayaori_editor_media_v1"
#define AY_EDITOR_MEDIA_PAGE_V1 128u
#define AY_EDITOR_MEDIA_LIMIT_V1 65535u
#define AY_EDITOR_MEDIA_LABEL_V1 128u
#define AY_EDITOR_MEDIA_NAME_V1 96u

enum AyMediaStatusV1 {
    AY_MEDIA_EMPTY = 0,   /* no binding yet */
    AY_MEDIA_READY = 1,   /* one or more addressable programs */
    AY_MEDIA_MISSING = 2  /* project still expects specific content */
};

/* Snapshot key: both tokens are host-assigned and nonzero. A changed
 * catalog needs a fresh key, including after undo, detach or relink.
 * Use bounded NUL-terminated UTF-8 for display text, never a path. */
typedef struct AyMediaHeaderV1 {
    uint64_t instance;
    uint64_t revision;
    uint32_t status;
    uint32_t count;
    char label[AY_EDITOR_MEDIA_LABEL_V1];
} AyMediaHeaderV1;

typedef struct AyMediaRowV1 {
    uint32_t bank;    /* 14 bits */
    uint32_t program; /* 7 bits */
    char name[AY_EDITOR_MEDIA_NAME_V1];
} AyMediaRowV1;

/* Outputs belong to the caller for this call only. Return 1 for a
 * complete copy and 0 for failure. Never mix pages from different keys. */
typedef int32_t (*AyReadMediaHeaderV1)(void* user, AyMediaHeaderV1* out);
typedef int32_t (*AyReadMediaRowsV1)(void* user, uint64_t owner, uint64_t generation,
                                     uint32_t offset, uint32_t length, AyMediaRowV1* out);

/* Prompt for new content (0) or for the original digest (1). Complete = 1,
 * cancelled = 0, rejected = -1. Only a successful choice may replace data. */
typedef int32_t (*AyChooseMediaV1)(void* user, uint64_t owner, uint64_t generation,
                                   uint32_t match_digest);

/* Isolated preview at gain (0,1]; zero releases it. Does not select a
 * program. Return 1 on acceptance and 0 on rejection. */
typedef int32_t (*AyAuditionMediaV1)(void* user, uint64_t owner, uint64_t generation,
                                     uint32_t bank, uint32_t program, uint32_t note,
                                     float velocity);

/* Host-owned UI callbacks, all four required when the extension is used.
 * Check both tokens at entry and again after any nested user interaction.
 * The context and callbacks remain live until normal editor destruction. */
typedef struct AyEditorMediaV1 {
    uint32_t abi;
    uint32_t size;
    void* context;
    AyReadMediaHeaderV1 header;
    AyReadMediaRowsV1 rows;
    AyChooseMediaV1 choose;
    AyAuditionMediaV1 audition;
} AyEditorMediaV1;

/* Resolve AY_EDITOR_MEDIA_SYMBOL_V1 only inside the separately approved
 * editor companion. This substitutes only the base create call; the
 * returned handle belongs to that companion's AyEditorV1 lifecycle. */
typedef void* (*AyCreateMediaEditorV1)(const AyEditorHostV1* editor,
                                       const AyEditorMediaV1* service);

#ifdef __cplusplus
}
#endif
#endif
