// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_contact_v1.h"
#define OPENBG_COMFORT_TAG 0x314d4f43u /* COM1 */
#define OPENBG_COMFORT_ABI_V1 0x00010000u
typedef struct OpenBGAudioComfortV1 {
	OpenBGAudioContactV1 prefix;
	uint32_t tag, abi;
	/* Main thread. The actor type string is borrowed. */
	float (*impact_sensitivity)(const char *actor_type);
	/* Audio thread. Power is summed per-voice squared full-scale amplitude.
	   Colour selected action in place. No leading silence, no padding. */
	void (*shape_action)(void *effect,uint32_t frames,uint32_t channels,const float *power,float *action);
} OpenBGAudioComfortV1;
static inline const OpenBGAudioComfortV1 *openbg_comfort_v1(const OpenBGAudioV1 *api) {
	if (!api || api->size<sizeof(OpenBGAudioComfortV1) || !openbg_contact_v1(api)) return 0;
	const OpenBGAudioComfortV1 *p=(const OpenBGAudioComfortV1 *)api;
	return p->tag==OPENBG_COMFORT_TAG && p->abi==OPENBG_COMFORT_ABI_V1 &&
		p->impact_sensitivity && p->shape_action ? p : 0;
}
