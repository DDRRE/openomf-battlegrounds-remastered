// SPDX-License-Identifier: MIT
// OpenBG positional effects extension, v1. Plain C, native 64-bit ABI, cdecl.
// No private DSP or game objects are part of this interface.
#ifndef OPENBG_AUDIO_V1_H
#define OPENBG_AUDIO_V1_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define OPENBG_AUDIO_ABI_V1 0x00010000u
#define OPENBG_AUDIO_ENTRY_V1 "openbg_audio_query_v1"
typedef struct OpenBGAudioPlan {
    uint64_t opaque[128]; /* 1024 bytes, trivially copyable, 8-byte alignment, no owned pointers */
} OpenBGAudioPlan;
typedef struct OpenBGAudioEvent {
    uint32_t size, tick, index, crc32_s16, source_rate, sample_count;
    uint64_t step; /* unsigned 32.32 source frames per output frame */
    const char *package_name, *sound_name, *request_name;
    float source[3], listener[3], axes[9], left, right;
    /* axes = right.xyz, up.xyz, forward.xyz as stored by the engine.
       To transform an offset into listener space, dot it with each axis.
       All values, strings and service functions are borrowed only during prepare. */
    void *context;
    /* World-space collision triangles. Nine floats per triangle in original
       winding. An unchanged revision means identical geometry. 0 = unavailable. */
    uint32_t (*triangles)(void *context, const float **xyz, uint64_t *revision);
    /* One-way query. Returns 1 on intersection, 0 if clear, -1 if unavailable.
       Pass null for hit to request only a blocked test. */
    int32_t (*segment)(void *context, const float *a, const float *b, float *hit);
} OpenBGAudioEvent;
typedef struct OpenBGAudioV1 {
    uint32_t size, abi;
    const char *name;
    void *(*create)(uint32_t output_rate, uint32_t max_block_frames);
    void (*destroy)(void *effect);
    /* Main thread, for audible positional mono effects only, after game RNG.
       Set a zero-initialized plan and return 1 to send, otherwise return 0.
       May run concurrently with voice and render. No pointers may be retained. */
    int32_t (*prepare)(void *effect, const OpenBGAudioEvent *event, OpenBGAudioPlan *plan);
    /* Audio thread. Each block consists of zero or more voice calls feeding
       original resampled mono at offset zero (trailing silence omitted),
       then exactly one render for the whole block. No allocation, I/O, locks,
       waits, game calls or exceptions on this thread. Plan is read-only. */
    void (*voice)(void *effect, const OpenBGAudioPlan *plan, const float *mono, uint32_t count, float left, float right);
    /* Add wet stereo ONLY to a zeroed interleaved float buffer. The player
       retains dry audio including UI and music and does the final clamping. */
    void (*render)(void *effect, float *wet, uint32_t frames);
} OpenBGAudioV1;
/* Export with C linkage, return a static table for this ABI, null otherwise.
   Catch all exceptions inside the library. Never transfer allocation ownership. */
typedef const OpenBGAudioV1 *(*OpenBGAudioQueryV1)(uint32_t abi);
#ifdef __cplusplus
}
#endif
#endif
