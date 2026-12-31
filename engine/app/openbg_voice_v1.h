// SPDX-License-Identifier: MIT
#pragma once
#include "openbg_listening_v1.h"
#define OPENBG_VOICE_TAG 0x31434f56u /* VOC1 */
#define OPENBG_VOICE_ABI_V1 0x00010000u
typedef struct OpenBGAudioVoiceV1 {
	OpenBGAudioListeningV1 prefix;
	uint32_t tag, abi;
	/* At admission, select an optional response for a mono SFX voice.
	   Names are valid only during this call. Returning zero bypasses it. */
	uint32_t (*select_voice)(const void *effect,const char *package_name,const char *name,uint32_t loop);
	/* Callback thread. Four per-voice floats start at zero and survive
	   block boundaries. One playback-rate sample before pan and reflections. */
	float (*sample)(const void *effect,uint32_t id,float *state,float input);
	/* Confirmed contacts other than those landed by the listener. */
	void (*other_return)(void *effect,uint32_t frames,uint32_t channels,const float *mono,
	                     const float *positional,float *wet);
} OpenBGAudioVoiceV1;
static inline const OpenBGAudioVoiceV1 *openbg_voice_v1(const OpenBGAudioV1 *api) {
	if (!api || api->size<sizeof(OpenBGAudioVoiceV1) || !openbg_listening_v1(api)) return 0;
	const OpenBGAudioVoiceV1 *p=(const OpenBGAudioVoiceV1 *)api;
	return p->tag==OPENBG_VOICE_TAG && p->abi==OPENBG_VOICE_ABI_V1 &&
	       p->select_voice && p->sample && p->other_return ? p : 0;
}
