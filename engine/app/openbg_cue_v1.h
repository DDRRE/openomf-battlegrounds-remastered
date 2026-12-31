// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_voice_v1.h"
#define OPENBG_CUE_TAG 0x31455543u /* CUE1 */
#define OPENBG_CUE_ABI_V1 0x00010000u
#define OPENBG_CUE_ANNOUNCER 1u
#define OPENBG_CUE_ACTIVATION 2u
#define OPENBG_CUE_RESET 1u

typedef struct OpenBGCueSourceV1 {
    const char *package_name, *sound_name;
    const int16_t *pcm;
    uint32_t index, rate, frames, channels, crc32_s16, loop;
} OpenBGCueSourceV1;

typedef struct OpenBGAudioCueV1 {
    OpenBGAudioVoiceV1 prefix;
    uint32_t tag, abi;
    /* Main thread, while paused, after configureProgram. Returns a route
       mask. The caller owns opt-in and uses the obtained 2/8 layout. */
    uint32_t (*configure_cues)(void *effect, uint32_t channels);
    /* Main thread, after alternate selection. Nonzero returns an immutable,
       module-owned mono replacement of exactly the same rate and length.
       It remains valid until destroy. Zero keeps the normal voice path. */
    uint32_t (*prepare_cue)(void *effect, const OpenBGCueSourceV1 *source,
                           const int16_t **conditioned);
    /* Mixer thread. Inputs are pre-levelled mono, independent of world
       bearing. Null is silence. Always run while enabled to drain or reset.
       Output is replaced in SDL order, with no LFE. Host owns synthesis
       clock and final headroom. Zero requests centered input fallback. */
    int32_t (*process_cues)(void *effect,const float *announcer,const float *activation,
                            uint32_t frames,uint32_t flags,float *out);
} OpenBGAudioCueV1;

static inline const OpenBGAudioCueV1 *openbg_cue_v1(const OpenBGAudioV1 *api) {
    if (!api || api->size<sizeof(OpenBGAudioCueV1) || !openbg_voice_v1(api)) return 0;
    const OpenBGAudioCueV1 *p=(const OpenBGAudioCueV1 *)api;
    return p->tag==OPENBG_CUE_TAG && p->abi==OPENBG_CUE_ABI_V1 &&
           p->configure_cues && p->prepare_cue && p->process_cues ? p : 0;
}
