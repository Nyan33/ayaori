/* SPDX-License-Identifier: GPL-3.0-only
 * Ayaori SDK 2.2: opt-in bank transfer for a trusted companion editor.
 * UI/control only. The host resolves the approved processor and media type
 * from this instance. Never pass a path, raw project, or processor handle.
 */
#ifndef AYAORI_AY_EDITOR_BANK_V1_H
#define AYAORI_AY_EDITOR_BANK_V1_H

#include "ayeditor.h"
#include "ayplug_v2.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AY_EDITOR_BANK_ABI_V1 1u
#define AY_EDITOR_BANK_SYMBOL_V1 "ayaori_editor_bank_v1"

enum AyBankStatusV1 { AY_BANK_EMPTY=0, AY_BANK_READY=1, AY_BANK_MISSING=2 };

/* Host-generated nonzero tokens. Invalidate on any change to the target,
 * including undo, relink, ordinary edits, and project/instance replacement.
 * READY: exact length and SHA-256; MISSING: 0 bytes and expected SHA-256;
 * EMPTY: 0 bytes and zero digest. All reserved fields must be zero. */
typedef struct AyBankHeaderV1 {
    uint64_t instance, revision;
    uint32_t status, reserved;
    uint64_t bytes;
    uint8_t sha256[32];
} AyBankHeaderV1;

typedef int32_t (*AyReadBankHeaderV1)(void* user, AyBankHeaderV1* out);

/* Only for READY. Copy the complete bound playback bank, never raw takes.
 * Capacity must equal expected->bytes (1..AY_MAX_MEDIA_V2). Return 1 on
 * success or 0 without partial output. Do not retain the caller's buffer. */
typedef int32_t (*AyReadBankV1)(void* user, const AyBankHeaderV1* expected,
                                uint8_t* out, uint64_t capacity);

/* Explicit host file dialog. match_digest=1 relinks a MISSING bank by
 * original digest; 0 chooses a new bank. 1 success, 0 cancel, -1 rejected. */
typedef int32_t (*AyChooseBankV1)(void* user, const AyBankHeaderV1* expected,
                                  uint32_t match_digest);

/* Apply a generated playback bank, 1..AY_MAX_MEDIA_V2 bytes. The pointer
 * is borrowed only for this call. Host owns a private immutable copy,
 * computes its digest, validates it with a fresh approved processor and
 * commits atomically. Return 1 on commit or no-op; 0 on rejection. Never
 * accept a stale expected header or silently overwrite a missing bank. */
typedef int32_t (*AyApplyBankV1)(void* user, const AyBankHeaderV1* expected,
                                 const uint8_t* replacement, uint64_t bytes);

/* All callbacks required. Compare the entire expected header to current
 * host state at entry and before publishing. Reject reentrant edits.
 * A changed bank and matching patch form one undo step. No RT work. */
typedef struct AyEditorBankV1 {
    uint32_t abi, size;
    void* context;
    AyReadBankHeaderV1 header;
    AyReadBankV1 read;
    AyChooseBankV1 choose;
    AyApplyBankV1 apply;
} AyEditorBankV1;

/* Resolve only in the approved companion. This substitutes only create;
 * the same AyEditorV1 owns the returned handle through destroy. */
typedef void* (*AyCreateBankEditorV1)(const AyEditorHostV1* editor,
                                      const AyEditorBankV1* service);

#ifdef __cplusplus
}
#endif
#endif
