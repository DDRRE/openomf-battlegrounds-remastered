// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_cue_v1.h"

#define OPENBG_TUNER_TAG 0x314e5554u /* TUN1 */
#define OPENBG_TUNER_ABI_V1 0x00010000u
#define OPENBG_TUNER_BIT(id) (1u << ((id)-1u))

typedef struct OpenBGAudioTunerV1 {
    OpenBGAudioCueV1 prefix;
    uint32_t tag, abi;
    /* Game thread after configuration. Bits correspond to SET1 item IDs.
       DSP mode, channel layout and non-live choices still use SET1 Save. */
    uint32_t (*live_mask)(const void *effect);
    /* Game thread. Nonzero result is the accepted field mask. The current
       SET1 page is the schema. A null page restores launch values. This is
       session-only, validates before publishing and never writes the INI. */
    uint32_t (*preview)(void *effect,const OpenBGSettingsV1 *draft);
    /* Callback thread, once before each <=2048-frame mixer block, including
       no-music blocks. Adopt at most the latest complete published page.
       No allocation, locks, waits or files. */
    void (*begin_block)(void *effect);
} OpenBGAudioTunerV1;

static inline const OpenBGAudioTunerV1 *openbg_tuner_v1(const OpenBGAudioV1 *api) {
    if (!api || api->size<sizeof(OpenBGAudioTunerV1) || !openbg_cue_v1(api)) return 0;
    const OpenBGAudioTunerV1 *p=(const OpenBGAudioTunerV1 *)api;
    return p->tag==OPENBG_TUNER_TAG && p->abi==OPENBG_TUNER_ABI_V1 &&
           p->live_mask && p->preview && p->begin_block ? p : 0;
}
