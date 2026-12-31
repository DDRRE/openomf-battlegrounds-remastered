#pragma once
#include <math.h>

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
