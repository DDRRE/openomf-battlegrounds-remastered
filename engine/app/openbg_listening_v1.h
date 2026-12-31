// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_comfort_v1.h"
#define OPENBG_LISTENING_TAG 0x3154534cu /* LST1 */
#define OPENBG_LISTENING_ABI_V1 0x00010000u
#define OPENBG_LISTENING_HDR 1u
#define OPENBG_LISTENING_BASS 2u
#define OPENBG_LISTENING_IMPACT 4u
#define OPENBG_LISTENING_COMPETITIVE 8u

typedef struct OpenBGAudioListeningV1 {
	OpenBGAudioComfortV1 prefix;
	uint32_t tag, abi;
	/* Called after configure, before the device starts. Reports effective routes. */
	uint32_t (*options)(const void *effect);
	/* Only the live audio thread. Mono is the original already-levelled landed
	   hit group. Positional is the same group panned by the player. Write the
	   added room/body signal to the existing positional buffer, never music.
	   No borrowing across blocks or device changes. */
	void (*landed_return)(void *effect,uint32_t frames,uint32_t channels,const float *mono,
						  const float *positional,float *wet);
} OpenBGAudioListeningV1;
static inline const OpenBGAudioListeningV1 *openbg_listening_v1(const OpenBGAudioV1 *api) {
	if (!api || api->size<sizeof(OpenBGAudioListeningV1) || !openbg_comfort_v1(api)) return 0;
	const OpenBGAudioListeningV1 *p=(const OpenBGAudioListeningV1 *)api;
	return p->tag==OPENBG_LISTENING_TAG && p->abi==OPENBG_LISTENING_ABI_V1 &&
		p->options && p->landed_return ? p : 0;
}
