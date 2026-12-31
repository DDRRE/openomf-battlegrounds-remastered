// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_badge_v1.h"
#define OPENBG_CONTACT_TAG 0x31544343u /* CCT1 */
#define OPENBG_CONTACT_ABI_V1 0x00010000u

/* One trigger at the first audible frame of each confirmed local contact.
   1.0 = landed, 0.5 = received, 0 = no new contact. The plugin returns an
   ambience gain in [0,1] per frame. Music, direct sound and warnings are
   outside of this path. Called on the mixer thread. No locks or allocation. */
typedef struct OpenBGAudioContactV1 {
	OpenBGAudioBadgeV1 prefix;
	uint32_t tag, abi;
	void (*ambience_gain)(void *effect, uint32_t frames, const float *triggers, float *gains);
} OpenBGAudioContactV1;

static inline const OpenBGAudioContactV1 *openbg_contact_v1(const OpenBGAudioV1 *api) {
	if (!api || api->size < sizeof(OpenBGAudioContactV1) || !openbg_badge_v1(api)) return 0;
	const OpenBGAudioContactV1 *p=(const OpenBGAudioContactV1 *)api;
	return p->tag==OPENBG_CONTACT_TAG && p->abi==OPENBG_CONTACT_ABI_V1 && p->ambience_gain ? p : 0;
}
