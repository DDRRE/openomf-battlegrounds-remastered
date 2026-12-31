// SPDX-License-Identifier: MIT
// Optional generic extension to the existing OpenBGAudioV1 table. Include after
// the player's audio v1 header. Nothing in the base layout or query changes.
#ifndef OPENBG_SCENE_V1_H
#define OPENBG_SCENE_V1_H
#include "openbg_audio_v1.h"
#ifdef __cplusplus
extern "C" {
#endif
#define OPENBG_SCENE_TAG 0x53434e31u
#define OPENBG_SCENE_ABI_V1 0x00010000u
typedef uint32_t (*OpenBGFetchSceneV1)(void *context, const float **xyz, uint64_t *revision);
typedef struct OpenBGAudioSceneV1 {
    OpenBGAudioV1 base;
    uint32_t tag, version;
    /* Optional. Call synchronously at level load, on the game thread before
       play. The callback and its result are borrowed for this call only.
       Revisions have the same identity as event.triangles for this instance.
       Call with null fetch to invalidate. Return 1 if prepared, 2 if queued
       from an owned copy or 0 if declined. The host need not poll or wait.
       This function is never required for a plug-in to process events. */
    int32_t (*scene)(void *effect, void *context, OpenBGFetchSceneV1 fetch);
} OpenBGAudioSceneV1;
static inline const OpenBGAudioSceneV1 *openbg_scene_v1(const OpenBGAudioV1 *api) {
    if (!api || api->abi != OPENBG_AUDIO_ABI_V1 || api->size < sizeof(OpenBGAudioSceneV1)) return 0;
    const OpenBGAudioSceneV1 *p = (const OpenBGAudioSceneV1 *)api;
    return (p->tag == OPENBG_SCENE_TAG && p->version == OPENBG_SCENE_ABI_V1 && p->scene) ? p : 0;
}
#ifdef __cplusplus
}
#endif
#endif
