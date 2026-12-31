// SPDX-License-Identifier: MIT
// Optional program audio extension. Include after the base player header.
// Prefix, export, create, destroy and all earlier calls are unchanged.
#ifndef OPENBG_PROGRAM_V1_H
#define OPENBG_PROGRAM_V1_H
#include "openbg_surround_v1.h"
#ifdef __cplusplus
extern "C" {
#endif
#define OPENBG_PROGRAM_TAG 0x50524731u
#define OPENBG_PROGRAM_ABI_V1 0x00010000u
#define OPENBG_PROGRAM_MUSIC 1u
#define OPENBG_PROGRAM_AUDIENCE 2u
#define OPENBG_PROGRAM_RESET_MUSIC 1u
typedef struct OpenBGProgramInfoV1 {
    uint32_t size, routes, music_delay_frames, reserved;
    // Bounded, NUL-terminated, printable UTF-8 status for the player settings page.
    char requested[64], effective[64], reason[96];
} OpenBGProgramInfoV1;
typedef struct OpenBGAudioProgramV1 {
    OpenBGAudioSurroundV1 prefix;
    uint32_t tag, version;
    // Once on the player thread, after create and before starting the device.
    // Borrowed full UTF-8 path (or null) to the optional plug-in settings file.
    // Pass the obtained channel count, 2 or 8. Zero declines all extra routes.
    // A stereo device never grants the music route. The player keeps stereo music.
    int32_t (*configure)(void *effect, uint32_t channels, const char *settings,
                         OpenBGProgramInfoV1 *info);
    // Audio thread. Inputs are separate, already levelled. Null if inactive.
    // Consume music in order, once. Reset its history on stop or hard restart,
    // never between seamlessly chained segments. Audience has no world bearing.
    // Write only the negotiated routes to zeroed frames*channels (SDL order).
    // Zero return requests a direct stereo/centered fallback for this block.
    // May run concurrently with prepare. No .1, allocations, locks, waits,
    // callbacks, game references or files. The host owns final headroom.
    int32_t (*process)(void *effect, const float *music_lr, const float *audience_mono,
                       uint32_t frames, uint32_t flags, float *out);
} OpenBGAudioProgramV1;
static inline const OpenBGAudioProgramV1 *openbg_program_v1(const OpenBGAudioV1 *api) {
    if (!api || api->size < sizeof(OpenBGAudioProgramV1) || !openbg_surround_v1(api)) return 0;
    const OpenBGAudioProgramV1 *p=(const OpenBGAudioProgramV1 *)api;
    return p->tag==OPENBG_PROGRAM_TAG && p->version==OPENBG_PROGRAM_ABI_V1 &&
           p->configure && p->process ? p : 0;
}
#ifdef __cplusplus
}
#endif
#endif
