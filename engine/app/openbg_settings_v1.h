// SPDX-License-Identifier: MIT
// Optional audio settings. The player owns the menu and all of its input.
#ifndef OPENBG_SETTINGS_V1_H
#define OPENBG_SETTINGS_V1_H
#include "openbg_program_v1.h"
#ifdef __cplusplus
extern "C" {
#endif

#define OPENBG_SETTINGS_TAG 0x53455431u
#define OPENBG_SETTINGS_ABI_V1 0x00010000u
#define OPENBG_SETTINGS_MAX 12u
#define OPENBG_CHOICES_MAX 8u

/* All captions are printable ASCII, NUL terminated, with no markup.
   A choice has min_value=0, max_value=choices-1 and step=1. A numeric
   field has choices=0 and a positive step. All endpoints, value and
   default_value must be reachable from min_value in whole steps.
   Optional numeric off position: when min_value > 0, a nonempty
   choice[0] labels a separate allowed value 0 below min_value. */
typedef struct OpenBGSettingV1 {
    uint32_t id, choices;  /* nonzero unique id in this schema */
    int32_t value, default_value, min_value, max_value, step;
    char label[32], unit[12];
    char choice[OPENBG_CHOICES_MAX][24];
} OpenBGSettingV1;

typedef struct OpenBGSettingsV1 {
    uint32_t size, count;
    uint64_t revision;  /* opaque version of the settings read, for stale saves */
    char title[40];
    OpenBGSettingV1 items[OPENBG_SETTINGS_MAX];
} OpenBGSettingsV1;

typedef struct OpenBGAudioSettingsV1 {
    OpenBGAudioProgramV1 prefix;
    uint32_t tag, version;
    /* Player thread only after configure. No pointers retained. Read on
       menu open into a zeroed struct with size initialized. Return 1 on
       success, otherwise no settings entry. No device or DSP changes. */
    int32_t (*read_settings)(void *effect, OpenBGSettingsV1 *out);
    /* Only after explicit Save. Same schema and revision with edited
       values only. Check ranges and revision again, preserve unrelated
       settings. Save atomically to the configured file for NEXT launch.
       Return 1 on success, -1 on stale, 0 on other failure. Any failure
       leaves existing file and audio unchanged. No UI or device calls.
       Both functions may run concurrently with the mixer. */
    int32_t (*save_settings)(void *effect, const OpenBGSettingsV1 *draft);
} OpenBGAudioSettingsV1;

static inline const OpenBGAudioSettingsV1 *openbg_settings_v1(const OpenBGAudioV1 *api) {
    if (!api || api->size < sizeof(OpenBGAudioSettingsV1) || !openbg_program_v1(api)) return 0;
    const OpenBGAudioSettingsV1 *p=(const OpenBGAudioSettingsV1 *)api;
    return p->tag==OPENBG_SETTINGS_TAG && p->version==OPENBG_SETTINGS_ABI_V1 &&
           p->read_settings && p->save_settings ? p : 0;
}
#ifdef __cplusplus
}
#endif
#endif
