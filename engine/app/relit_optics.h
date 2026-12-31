// OpenGL 4.1 scene passes, separate from the display and GUI.
// Work in floating point throughout. The alpha lane carries linearized
// depth through both detail passes, then holds low-frequency luminance.
// The linear sharpening pass uses the contrast-adaptive sharpening method.
// Credit to AMD, SLSNe and Marty McFly for the method and reference shader.
// LICENSE
// =======
// Copyright (c) 2017-2019 Advanced Micro Devices, Inc. All rights reserved.
// -------
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
// files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
// modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
// -------
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
// Software.
// -------
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
// WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL THE AUTHORS OR
// COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
// ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE
#pragma once
namespace relit::shader {
constexpr auto optics=R"glsl(#version 410 core
in vec2 uv;
out vec4 outputColour;
uniform vec2 pixel, projDepth;
uniform sampler2D image, surface, emission;
uniform float strength;
uniform bool hasEmission;
const vec3 weights=vec3(.299,.587,.114);
float grey(vec3 v){return dot(weights,v);}
float lum(vec3 v){return dot(vec3(.2126,.7152,.0722),v);}
vec4 at(vec2 p){return texture(image,uv+pixel*p);}
vec3 tap(float x,float y){return at(vec2(x,y)).rgb;}
float zBuffer(float distanceZ) {
    return distanceZ<=0. ? 1. : clamp(.5*(1.-projDepth.x+projDepth.y/distanceZ),0.,1.);
}
vec3 linear(vec3 c) {
    return mix(c/12.92,pow(max((c+.055)/1.055,vec3(0)),vec3(2.4)),greaterThan(c,vec3(.04045)));
}
vec3 code(vec3 c) {
    return mix(12.92*c,1.055*pow(max(c,vec3(0)),vec3(1./2.4))-.055,greaterThan(c,vec3(.0031308)));
}
#if LENS == 0
// Give steep, long edges the sub-pixel coverage they lack. The dark
// and relative cutoffs leave repeated texture patterns alone.
void main(){
    vec3 c=tap(0,0);
    float z=zBuffer(abs(texture(surface,uv).w));
    float eye=z/max(1.,1000.-999.*z);
    float m=grey(c), t=grey(tap(0,1)), b=grey(tap(0,-1)), l=grey(tap(-1,0)), r=grey(tap(1,0));
    float top=max(m,max(max(t,b),max(l,r))), low=min(m,min(min(t,b),min(l,r)));
    float range=top-low;
    if (range>=max(.267,.20*top)) {
        float tl=grey(tap(-1,1)), tr=grey(tap(1,1)), bl=grey(tap(-1,-1)), br=grey(tap(1,-1));
        float h=abs(tl+bl-2.*l)+abs(tr+br-2.*r)+2.*abs(t+b-2.*m);
        float v=abs(tl+tr-2.*t)+abs(bl+br-2.*b)+2.*abs(l+r-2.*m);
        vec2 along=(h>=v)?vec2(1,0):vec2(0,1);
        vec2 across=along.yx;
        float nearA=h>=v?t:r, nearB=h>=v?b:l;
        if(abs(nearB-m)>abs(nearA-m)){nearA=nearB;across=-across;}
        float midpoint=(m+nearA)*.5;
        float cutoff=abs(nearA-m)*.25;
        float offset=0., shortest=24., total=0.;
        bool same=false;
        for(int s=-1;s<=1;s+=2) {
            float hit=0., delta=0.;
            for(int i=0;i<6;i++) {
                hit+=i==0?1.:i==1?1.5:i<4?2.:4.;
                delta=grey(at(along*(float(s)*hit)+across*.5).rgb)-midpoint;
                if(abs(delta)>=cutoff) break;
            }
            total+=hit;
            if (shortest>hit) {shortest=hit; same=delta*(m-midpoint)>0.;}
        }
        float coverage=smoothstep(0.,range,abs((2.*(l+r+t+b)+tl+tr+bl+br)/12.-m));
        offset=max(coverage*coverage,same?0.:.5-shortest/total);
        c=at(across*offset).rgb;
    }
    outputColour=vec4(c,eye);
}
#elif LENS == 1
// Contrast-adaptive sharpening in linear RGB. Use both the cross and
// diagonal neighborhood to avoid emphasizing high-contrast outlines.
void main(){
    vec4 src=texture(image,uv);
    vec3 c=linear(src.rgb),lo=c,hi=c,total=vec3(0);
    const vec2 dirs[4]=vec2[4](vec2(1,0),vec2(0,1),vec2(-1,0),vec2(0,-1));
    for (int i=0;i<4;i++) {
        vec3 p=linear(at(dirs[i]).rgb);
        lo=min(lo,p);hi=max(hi,p);total+=p;
    }
    vec3 lo9=lo,hi9=hi;
    for (int j=0;j<4;j++) {
        vec3 p=linear(at(dirs[j]+dirs[(j+1)%4]).rgb);
        lo9=min(lo9,p);hi9=max(hi9,p);
    }
    vec3 maximum=max(hi+hi9,vec3(.00001));
    vec3 headroom=min(lo+lo9,2.-maximum);
    vec3 k=sqrt(clamp(headroom/maximum,0.,1.))/(8.-3.*.841);
    vec3 filtered=clamp(c+(4.*c-total)*k/(1.-4.*k),0.,1.);
    outputColour=vec4(code(mix(c,filtered,.930*strength)),src.a);
}
#elif LENS == 2
// Depth-limited local contrast. A continuous color edge on a flat
// panel can carry detail even when a nearer silhouette cannot.
void main(){
    vec4 c=texture(image,uv);
    vec4 delta=vec4(0);
    for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++)
        if(i!=0 || j!=0) delta+=(c-at(vec2(i,j)))*((i==0||j==0)?2.:1.);
    float depthWeight=max(0.,1.-4000.*abs(delta.a));
    vec3 slope=sign(delta.rgb)*log(vec3(1)+abs(delta.rgb)*(.381*depthWeight))*.60;
    vec3 contact=min(c.rgb,1.-c.rgb);
    outputColour=vec4(c.rgb+contact*slope*strength,c.a);
}
#elif LENS == 3
// Filter along the local normal. Unlike temporal jitter the sampling
// pattern stays fixed when a pad, camera and actor are stationary.
void main(){
    vec4 c=texture(image,uv);
    vec2 gradient=vec2(grey(tap(0,1)-tap(0,-1)),grey(tap(1,0)-tap(-1,0)));
    float norm=length(gradient);
    vec3 v=c.rgb;
    if (norm>=1./16.) {
        vec2 dir=gradient/norm;
        vec2 tangent=dir*vec2(.5,-.5);
        vec3 inner=at(tangent).rgb+at(-tangent).rgb;
        vec3 outer=at(.9*dir).rgb+at(-.9*dir).rgb;
        v=mix(v,(v+inner*.90+outer*.75)/4.30,min(1.,norm*10.));
    }
    outputColour=vec4(v,c.a);
}
#elif LENS == 8
// Both optical pyramids reuse the linear-light scene's reduction
// buffers. Make a fresh source after the edges and detail pass.
uniform int level, family;
void main() {
    vec2 d=pixel*(family==0 ? 1. : (.875+float(level)*.42));
    vec4 c=texture(image,uv)*.20;
    c+=.20*(texture(image,uv+d)+texture(image,uv-d));
    d.x=-d.x;
    c+=.20*(texture(image,uv+d)+texture(image,uv-d));
    if (level==0) {
        vec3 v=clamp(c.rgb,0.,1.);
        if (family==0) {
            float mean=dot(v,vec3(.333));
            float k=pow(mean,2.45)*(.844*.844*.844)/(mean+.001);
            c=vec4(mix(vec3(mean),v,.898)*k,mean);
        } else {
            vec3 light=linear(v);
            float peak=max(light.r,max(light.g,light.b));
            vec3 lifted=light*(peak/max(.01,1.-peak));
            c=vec4(lifted,lum(lifted));
        }
    }
    outputColour=c;
}
#elif LENS == 9
// Integrate a low resolution field into a single exposure value. No
// CPU readback, and no light from menus or other local seats.
uniform bool first;
uniform int family;
uniform sampler2D previous;
uniform float seconds;
void main() {
    float sum=0.;
    for(int y=0;y<8;++y) for(int x=0;x<12;++x)
        sum+=texture(image,(vec2(x,y)+.5)/vec2(12,8)).a;
    float value=sum/96.;
    if (family==1) value=clamp(3.*value,.246,1.);
    float rate=family==0 ? 2.138 : 1./2.67;
    if (!first) value=mix(texelFetch(previous,ivec2(0),0).r,value,clamp(rate*seconds,0.,1.));
    outputColour=vec4(value);
}
#elif LENS == 4 || LENS == 5
uniform sampler2D scatter0,scatter1,scatter2,scatter3,scatter4,scatter5,scatter6;
uniform sampler2D meter;
uniform float veil;
vec3 gatherLight(sampler2D plane) {
    vec2 stepUV=.5/vec2(textureSize(plane,0));
    vec2 crossUV=stepUV*vec2(1,-1);
    return (texture(plane,uv+stepUV).rgb+texture(plane,uv-stepUV).rgb+
            texture(plane,uv+crossUV).rgb+texture(plane,uv-crossUV).rgb)*.25;
}
void main() {
    vec4 c=texture(image,uv);
    float measured=texelFetch(meter,ivec2(0),0).r;
#if LENS == 4
    // Seven scale weights. The preset assigns zero to the first.
    vec3 fog=(.210*gatherLight(scatter1)+.059*gatherLight(scatter2)+
              .182*gatherLight(scatter3)+.405*gatherLight(scatter4)+
              .243*gatherLight(scatter5)+.690*gatherLight(scatter6))/1.789;
    float exposure=mix(1.,1./max(.25,8.*(measured+.001)),.133)*exp2(.001);
    vec3 e=max(vec3(0),(c.rgb+fog)*exposure);
    vec3 v=e/pow(1.+pow(e,vec3(5.841)),vec3(1./5.841));
#else
    // A separate flare in linear light, with its own, slower meter.
    vec3 fog=(9.*gatherLight(scatter0)+6.*gatherLight(scatter1)+
              3.*gatherLight(scatter2)+2.*gatherLight(scatter3)+
              6.*gatherLight(scatter4))/9.;
    vec3 light=linear(clamp(c.rgb,0.,1.));
    vec3 e=(light/max(vec3(.01),1.-light)+fog*(1.88/100.))*mix(1.,1.171/max(measured,.246),.138);
    vec3 v=code(e/(1.+e));
#endif
    outputColour=vec4(mix(c.rgb,v,veil),c.a);
}
#elif LENS == 6
// Tone separation, then a gentle tint. Preserve the available
// saturated red and yellow detail in a self-lit projectile.
vec3 surround(float radius) {
    vec3 s=vec3(0);
    for(int i=-1;i<=1;i+=2) {
        float j=float(i)*radius;
        s+=tap(2.5*j,0)+tap(0,2.5*j)+tap(1.5*j,1.5*j)+tap(1.5*j,-1.5*j);
    }
    return s;
}
void main(){
    vec3 c=tap(0,0);
    vec3 shoulder=c;
    vec3 radiusContrast=surround(1.114)*.010-surround(1.148)*.005;
    vec3 adjustment=(shoulder+radiusContrast)*(1.114-1.148);
    vec3 film=pow(abs(shoulder+adjustment),vec3(1.164))+adjustment;
    float peak=max(max(c.r,c.g),c.b);
    // Keep bright detail on the tone curve. A second fill after both
    // bloom fields washed out red ridges in fire and the rims of lamps.
    // Preserve shadow separation after the power curve.
    film+=.021*smoothstep(.01,.14,peak)*(1.-smoothstep(.13,.55,peak));
    film*=mix(vec3(1.),vec3(.550,.430,.420)*2.55,.141);
    float factor=hasEmission ? smoothstep(.12,.90,lum(texture(emission,uv).rgb)) : 0.;
    vec3 outc=film;
    if (texture(surface,uv).w<0.) {
        // Keep local fillets and vents distinct under the soft light.
        float body=1.-factor;
        float y=lum(outc);
        float mid=smoothstep(.09,.33,y)*(1.-smoothstep(.35,.80,y));
        outc-=.036*mid*body;
    }
    outputColour=vec4(outc,lum(outc));
}
#else
)glsl"
#include "relit_pyramid.h"
#include "relit_desert.h"
#include "relit_practice_wake.inc"
R"glsl(
#ifdef FIGHTER_SOURCE
uniform sampler2D fighterSource,fighterPaint;
uniform float fighterStrength;
uniform bool hasFighterPaint;
#endif
uniform float plantRing;
// PowerPlantBaseGeometry / MainFloor only. The charge ring spans radii
// 31..63 at height 162.44. Its inset skirt meets the floor at radius 72.
vec3 plantFinish(vec3 display,vec4 g) {
    ivec2 p=ivec2(gl_FragCoord.xy);
    if (texelFetch(authored,p,0).a>0. || any(greaterThan(texelFetch(emission,p,0).rgb,vec3(0)))) return display;
    vec3 ray=deckToWorld*vec3((uv*2.-1.)/deckFocal,-1.);
    vec3 pos=deckEye+ray*g.w;
    float radius=length(pos.xz);
    if (radius<72.5 || radius>200. || abs(pos.y-139.91)>.21 || ray.y>=-.015) return display;
    float skirt=1.-smoothstep(80.,109.,radius);
    vec3 result=display*(1.-skirt*vec3(.34,.23,.17));
    vec2 delta=(162.44-pos.y)*ray.xz/(-ray.y);
    float r=length(pos.xz+delta);
    float rim=1.-smoothstep(2.,19.,abs(r-51.));
    float grain=smoothstep(.09,.38,lum(display));
    float coat=smoothstep(86.,109.,radius)*(1.-smoothstep(147.,200.,radius));
    float energy=rim*coat*grain*(1.-smoothstep(135.,200.,length(delta)));
    result*=1.-coat*vec3(.19,.125,.11);
    result+=(1.-result)*vec3(.0,.042,.059)*energy;
    return mix(display,result,plantRing);
}
// Shape midtone contrast without a sharp high-pass halo on the HUD.
// The shader also returns the depth needed for subsequent world labels.
void main(){
    vec4 c=texture(image,uv);
    vec4 g=texture(surface,uv);
    gl_FragDepth=zBuffer(abs(g.w));
    vec3 rgb=c.rgb;
    float y=lum(rgb);
    float avg=0.;
    float receiver=seamReceiver(g);
    float gold=0.;
    for(int k=0;k<12;++k) {
        float angle=2.39996323*float(k);
        float radius=sqrt((float(k)+.5)/12.)*9.;
        vec4 tapColour=at(vec2(cos(angle),sin(angle))*radius);
        avg+=tapColour.a;
        if (receiver>0.) gold+=giltLight(tapColour.rgb)*(1.-.07*radius);
    }
    float signal=.5+.5*(y-avg/12.);
    if(signal<.5) signal=mix(signal,smoothstep(0.,1.,signal),.40);
    float mask=smoothstep(40./255.,60./255.,avg/12.)*(1.-smoothstep(164./255.,246./255.,avg/12.));
    float high=signal<.49 ? y-y*y : sqrt(max(y,0.))-y;
    float scale=1.+.363*mask*high*(2.*signal-1.)/max(.01,y);
    rgb*=scale;
    float chroma=max(rgb.r,max(rgb.g,rgb.b))-min(rgb.r,min(rgb.g,rgb.b));
    vec3 pigment=rgb-lum(rgb);
    float amount=.526*max(0.,1.-chroma);
    vec3 display=clamp(rgb+amount*pigment,0.,1.);
    // A bright particle has already been through two bloom shoulders
    // and the scene tone curve. Restore local contrast at the very end
    // using only visible, depth-tested additive light. Keep the residual
    // headroom in each channel to distinguish the hottest ridges.
    if (hasEmission) {
        vec3 e=max(texture(emission,uv).rgb,vec3(0));
        float peak=max(e.r,max(e.g,e.b));
        vec3 hue=e/max(.001,peak);
        float coloured=smoothstep(.05,.62,1.-min(hue.r,min(hue.g,hue.b)));
        float response=smoothstep(.09,.71,peak)*(.32+.68*coloured);
        float heat=peak/(peak+1.8);
        vec3 light=pow(hue,vec3(1.65))*(.52+heat*.72);
        // A white-hot filament inside blue energy, amber inside fire.
        float arc=smoothstep(.34,.90,hue.b)*smoothstep(.12,.82,hue.g);
        light+=vec3(.19,.24,.13)*heat+vec3(3.4)*arc*smoothstep(.42,2.1,peak);
        light+=vec3(.55,.60,.46)*smoothstep(1.25,3.5,peak)*(1.-arc);
        display+=(1.-display)*response*(1.-exp(-light));
    }
    // Apply after the neighbourhood filters so light cannot bleed into a fighter.
    if (wakeCount>0 && g.w>0. && g.y>.78) display=practiceFloorWake(display,g.w);
    if (plantRing>0. && g.w>0. && g.y>.99) display=plantFinish(display,g);
    if (pyramidStrength>0. && g.w>0. && g.w<850. && g.y>=1.64)
        display=pyramidFinish(display,g);
    if (desertTrim>0. && g.w>0. && g.w<=650.)
        display=desertGilt(display,g.w);
    if (receiver>0.) {
        float spread=gold/(.88+gold);
        float center=giltLight(c.rgb);
        display+=receiver*((1.-display)*vec3(.30,.158,.025)*spread*(1.-.86*center)
                            -display*.14*center*(1.-spread));
    }
    if (desertHaze>0. && g.w>650.) {
        // Binary rejection reveals the perimeter of soft lamp sprites.
        float energy;
        if (hasEmission) {
            vec3 e=texelFetch(emission,ivec2(gl_FragCoord.xy),0).rgb;
            energy=max(e.r,max(e.g,e.b));
        } else energy=texelFetch(authored,ivec2(gl_FragCoord.xy),0).a;
        if (energy<.40)
            display=mix(desertAir(display,g.w),display,smoothstep(.015,.40,energy));
    }
#ifdef FIGHTER_SOURCE
    // Only visible fighter surfaces, after the last exposure and neighbourhood read.
    ivec2 p=ivec2(gl_FragCoord.xy);
    if (g.w<0. && texelFetch(authored,p,0).a<=0. &&
        !any(greaterThan(texelFetch(emission,p,0).rgb,vec3(0)))) {
        vec3 reflected=textureLod(fighterSource,uv,0.).rgb*6.;
        float brightest=max(reflected.r,max(reflected.g,reflected.b));
        float coverage=fighterStrength*min(1.,length(g.xyz));
        if (hasFighterPaint) {
            // Lacquer reflects the light colour at its peak. An additive
            // pass confined to SDR headroom leaves the lit paint too blue.
              vec2 authoredMetal=texelFetch(fighterPaint,p,0).rg;
              float paint=smoothstep(.15,.65,authoredMetal.x);
              float glint=smoothstep(.18,.64,brightest);
            vec3 lamp=mix(vec3(1),reflected/max(brightest,.001),.12);
              vec3 warm=mix(vec3(1.,.75,.32),vec3(1.,.94,.72),glint*glint);
              lamp=mix(lamp,lamp*warm,authoredMetal.y*.92);
              display=mix(display,lamp*mix(.68,.98,glint),paint*coverage*glint);
        } else {
            float k=min(1.,.52/max(brightest,.001))*coverage;
            display+=reflected*k*(1.-display);
        }
    }
#endif
    outputColour=vec4(display,1.);
}
#endif
)glsl";
} // namespace relit::shader
