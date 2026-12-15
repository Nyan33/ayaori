/* SPDX-License-Identifier: GPL-3.0-only
 * Structural checks on approved UI objects, not a file parser or a trust grant.
 * Hosts must hash the actual bytes and validate them with the processor.
 */
#ifndef AYAORI_AYCHECK_EDITOR_BANK_V1_H
#define AYAORI_AYCHECK_EDITOR_BANK_V1_H
#include "ay_editor_bank_v1.h"
#include <string.h>

static inline int ay_valid_bank_service_v1(const AyEditorBankV1* s) {
    return s && s->abi==AY_EDITOR_BANK_ABI_V1 && s->size>=sizeof(*s) &&
           s->header && s->read && s->choose && s->apply;
}
static inline int ay_valid_bank_header_v1(const AyBankHeaderV1* h) {
    static const uint8_t zero[32]={0};
    if(!h || !h->instance || !h->revision || h->reserved)return 0;
    switch(h->status){
    case AY_BANK_EMPTY:return !h->bytes && !memcmp(h->sha256,zero,32);
    case AY_BANK_READY:return h->bytes && h->bytes<=AY_MAX_MEDIA_V2;
    case AY_BANK_MISSING:return !h->bytes;
    default:return 0;
    }
}
/* Current is host-owned. A byte count or a track number alone is not a key. */
static inline int ay_bank_matches_v1(const AyBankHeaderV1* current,const AyBankHeaderV1* expected) {
    return ay_valid_bank_header_v1(current) && expected && !expected->reserved &&
           current->instance==expected->instance && current->revision==expected->revision &&
           current->status==expected->status && current->bytes==expected->bytes &&
           !memcmp(current->sha256,expected->sha256,32);
}
static inline int ay_valid_bank_copy_v1(const AyBankHeaderV1* current,
                                        const AyBankHeaderV1* expected,
                                        const uint8_t* out,uint64_t capacity) {
    return out && ay_bank_matches_v1(current,expected) && current->status==AY_BANK_READY &&
           capacity==current->bytes;
}
static inline int ay_valid_bank_apply_v1(const AyBankHeaderV1* current,
                                         const AyBankHeaderV1* expected,
                                         const uint8_t* data,uint64_t bytes) {
    return data && bytes && bytes<=AY_MAX_MEDIA_V2 && ay_bank_matches_v1(current,expected) &&
           current->status!=AY_BANK_MISSING;
}
#endif
