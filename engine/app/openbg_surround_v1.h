// SPDX-License-Identifier: MIT
// Optional 7.1 positional return for OpenBG. Include after the original v1 ABI.
// Plain C, native x64, same openbg_audio_query_v1 export and 56-byte v1 prefix.
#ifndef OPENBG_SURROUND_V1_H
#define OPENBG_SURROUND_V1_H
#include "openbg_scene_v1.h"
#include <math.h>
#ifdef __cplusplus
extern "C" {
#endif
#define OPENBG_SURROUND_TAG 0x53373131u
#define OPENBG_SURROUND_ABI_V1 0x00010000u
#include "pan71.h"
typedef struct OpenBGAudioSurroundV1 {
    OpenBGAudioSceneV1 prefix; /* scene callback may be null */
    uint32_t tag,version;
    /* Use this complete trio OR the stereo v1 trio for an effect's lifetime.
       create/destroy are unchanged. Plans are never interchangeable. */
    int32_t (*prepare71)(void *effect,const OpenBGAudioEvent *event,OpenBGAudioPlan *plan);
    void (*voice71)(void *effect,const OpenBGAudioPlan *plan,const float *mono,uint32_t frames,float left,float right);
    /* Wet only. Zeroed frames*8 floats, in SDL2 order. No dry signal or LFE. */
    void (*render71)(void *effect,float *wet,uint32_t frames);
    /* Optional and OFF by default. Only for an explicitly selected 80 Hz
       bass-managed positional bus. Process once per block AFTER direct+wet,
       BEFORE any front stereo program. Requires empty LFE on input. */
    void (*redirect71)(void *effect,float *positional,uint32_t frames);
} OpenBGAudioSurroundV1;
static inline const OpenBGAudioSurroundV1 *openbg_surround_v1(const OpenBGAudioV1 *api) {
    if (!api || api->abi!=OPENBG_AUDIO_ABI_V1 || api->size<sizeof(OpenBGAudioSurroundV1)) return 0;
    const OpenBGAudioSurroundV1 *p=(const OpenBGAudioSurroundV1 *)api;
    return (p->tag==OPENBG_SURROUND_TAG && p->version==OPENBG_SURROUND_ABI_V1 &&
            p->prepare71 && p->voice71 && p->render71) ? p : 0;
}
#ifdef __cplusplus
}
#endif
#endif
