// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_tuner_v1.h"

#define OPENBG_MIX_TAG 0x3158494du /* MIX1 */
#define OPENBG_MIX_ABI_V1 0x00010000u
#define OPENBG_MIX_MAX_PAGES 8u

typedef struct OpenBGAudioMixV1 {
    OpenBGAudioTunerV1 prefix;
    uint32_t tag,abi;
    /* UI thread only. Extra settings pages are independent editor sessions.
       Page indices are zero-based. All IDs are local to the selected page.
       These calls have the SET1 stale/save/validation semantics. */
    uint32_t (*page_count)(const void *effect);
    int32_t (*read_page)(void *effect,uint32_t page,OpenBGSettingsV1 *out);
    int32_t (*save_page)(void *effect,uint32_t page,const OpenBGSettingsV1 *draft);
    uint32_t (*live_mask)(const void *effect,uint32_t page);
    uint32_t (*preview_page)(void *effect,uint32_t page,const OpenBGSettingsV1 *draft);
    /* The TUN1 begin_block also adopts MIX1 previews. No new audio callback. */
} OpenBGAudioMixV1;

static inline const OpenBGAudioMixV1 *openbg_mix_v1(const OpenBGAudioV1 *api) {
    if(!api || api->size<sizeof(OpenBGAudioMixV1) || !openbg_tuner_v1(api))return 0;
    const OpenBGAudioMixV1 *mix=(const OpenBGAudioMixV1 *)api;
    return mix->tag==OPENBG_MIX_TAG && mix->abi==OPENBG_MIX_ABI_V1 && mix->page_count &&
           mix->read_page && mix->save_page && mix->live_mask && mix->preview_page ? mix:0;
}
