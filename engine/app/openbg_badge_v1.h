// SPDX-License-Identifier: MIT
// Optional square artwork supplied by an audio extension. The host uploads
// one ordinary UI texture and never needs a path, a decoder or a window API.
#ifndef OPENBG_BADGE_V1_H
#define OPENBG_BADGE_V1_H
#include "openbg_settings_v1.h"
#ifdef __cplusplus
extern "C" {
#endif
#define OPENBG_BADGE_TAG 0x42444731u
#define OPENBG_BADGE_ABI_V1 0x00010000u
typedef struct OpenBGAudioBadgeV1 {
    OpenBGAudioSettingsV1 prefix;
    uint32_t tag, version;
    uint32_t width, height, byte_count, reserved; /* 1..512 square, reserved=0 */
    /* Packed top-down RGBA8, straight alpha, same display codes as the UI.
       Immutable, owned by the module until unload. No callback or file. */
    const uint8_t *rgba;
} OpenBGAudioBadgeV1;

static inline const OpenBGAudioBadgeV1 *openbg_badge_v1(const OpenBGAudioV1 *api) {
    if (!api || api->size < sizeof(OpenBGAudioBadgeV1) || !openbg_settings_v1(api)) return 0;
    const OpenBGAudioBadgeV1 *p=(const OpenBGAudioBadgeV1 *)api;
    return p->tag==OPENBG_BADGE_TAG && p->version==OPENBG_BADGE_ABI_V1 &&
           p->width && p->width<=512 && p->width==p->height && !p->reserved &&
           p->byte_count==4*p->width*p->height && p->rgba ? p : 0;
}
#ifdef __cplusplus
}
#endif
#endif
