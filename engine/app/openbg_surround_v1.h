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
enum OpenBGChannel71 {
    OPENBG_FL=0, OPENBG_FR=1, OPENBG_FC=2, OPENBG_LFE=3,
    OPENBG_BL=4, OPENBG_BR=5, OPENBG_SL=6, OPENBG_SR=7, OPENBG_CHANNELS_71=8
};
/* Standard adjacent-speaker equal-power azimuth, in SDL2 channel order.
   Call on the game thread when computing direct volume. Right = -local X,
   forward = local Z. Pass the DS coordinates directly for relative sources.
   Preserve sqrt(left*left+right*right) as the voice amplitude. For a source
   with no planar bearing, use the front pair. Never route stereo/UI here. */
static inline void openbg_pan71(float right,float forward,float gain,float out[8]) {
    const double rad=0.017453292519943295769;
    static const int order[8]={OPENBG_FC,OPENBG_FR,OPENBG_SR,OPENBG_BR,OPENBG_BL,OPENBG_SL,OPENBG_FL,OPENBG_FC};
    static const double deg[8]={0,30,90,150,210,270,330,360};
    for(int i=0;i<8;++i) out[i]=0;
    if(!(gain>0) || !isfinite(gain) || !isfinite(right) || !isfinite(forward)) return;
    if(fabs((double)right)+fabs((double)forward)<1.e-6) {
        out[OPENBG_FL]=out[OPENBG_FR]=gain*0.70710678118654752f;
        return;
    }
    double angle=atan2((double)right,(double)forward)/rad;
    if(angle<0) angle+=360;
    int i=0;
    while(i<6 && angle>deg[i+1]) ++i;
    const double t=(angle-deg[i])/(deg[i+1]-deg[i]);
    if(t<1.e-7) out[order[i]]=gain;
    else if(t>1.-1.e-7) out[order[i+1]]=gain;
    else {
        out[order[i]]=gain*(float)cos(t*1.57079632679489661923);
        out[order[i+1]]=gain*(float)sin(t*1.57079632679489661923);
    }
}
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
