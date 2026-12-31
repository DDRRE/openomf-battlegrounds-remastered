// All passes use bottom-left texture coordinates. Only the presentation shader
// converts to a display transfer function. UI commands run after these passes.
#pragma once
namespace relit::shader {
constexpr auto vertex = R"glsl(#version 410 core
out vec2 uv;
void main() {
    uv = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2);
    gl_Position = vec4(uv * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

// MSAA at discontinuities. Never average signed depth, or a robot standing
// in front of a wall can falsely appear at the eye.
constexpr auto samples = R"glsl(#version 410 core
layout(location = 0) out vec4 rgb;
layout(location = 1) out vec4 surface;
layout(location = 2) out vec3 sparks;
layout(location = 3) out vec2 protect;
layout(location = 4) out vec2 paint;
uniform sampler2DMS colourMS, surfaceMS, emissionMS, focusMS;
uniform sampler2DMS paintMS;
uniform bool hasFocus, hasPaint;
uniform int sampleCount;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 sum = vec4(0);
    vec3 emit = vec3(0);
    vec4 best = vec4(0);
    float n = 0.0;
    bool fullDeck = true;
    // Protect a silhouette if any MSAA subsample belongs to it.
    protect = vec2(0);
    paint = vec2(0);
    for (int i=0; i<sampleCount; ++i) {
        vec4 a = texelFetch(surfaceMS,p,i);
        sum += clamp(texelFetch(colourMS,p,i),0.0,16.0);
        emit += texelFetch(emissionMS,p,i).rgb;
        if (a.w<0.0) n += 1.0;
        fullDeck = fullDeck && a.w>0.0 && dot(a.xyz,a.xyz)>2.25;
        if (hasFocus) {
            vec2 f=texelFetch(focusMS,p,i).rg;
            if (i==0 || f.x>protect.x) protect=f;
        }
        if (a.w!=0.0 && (best.w==0.0 || abs(a.w)<abs(best.w))) {
            best = a;
            // Positive depth can carry an opaque effect tag in the spare paint channel.
            paint = hasPaint ? texelFetch(paintMS,p,i).rg : vec2(0);
        }
    }
    rgb = sum/float(sampleCount);
    sparks = emit/float(sampleCount);
    if (best.w<0.0) best.xyz *= n/float(sampleCount);
    // Never let a partial plate stamp a reflection over an edge.
    if (!fullDeck && best.w>0.0 && dot(best.xyz,best.xyz)>2.25) best.xyz *= .5;
    surface = best;
}
)glsl";

// A small top-down projection of the same deformed triangles used in
// the colour pass. The two height extrema let the receiving surface
// distinguish boots at contact from a fighter several metres overhead.
constexpr auto contactVS = R"glsl(#version 410 core
layout(location=0) in vec3 vertex;
uniform vec3 origin;
out float height;
void main() {
    vec3 p=vertex-origin;
    gl_Position=vec4((p.xz+p.y*vec2(.26,-.29))/56.0,0,1);
    height=p.y;
}
)glsl";
constexpr auto contactFS = R"glsl(#version 410 core
in float height;
layout(location=0) out vec4 interval;
void main() {
    interval=vec4(128.0+height,128.0-height,1.0,1.0);
}
)glsl";

constexpr auto shade = R"glsl(#version 410 core
in vec2 uv;
out vec4 lit;
uniform sampler2D scene, surface;
uniform samplerCube radiance;
uniform mat3 toWorld;
uniform vec3 camera;
uniform vec2 focal, pixel;
uniform bool hasCube, quality, reflections;
uniform int debugView, nLights, nCasters;
uniform sampler2D silhouettes;
uniform vec3 caster[8];
uniform float contactStrength;
uniform float paintAmount;
uniform bool optics;
uniform vec4 lights[8], energy[8];
uniform int nBolts;
uniform vec4 bolt[8];
uniform sampler2D boltSource;
uniform bool separateBolt;
const vec3 Y = vec3(0.2126, 0.7152, 0.0722);
float max3(vec3 x) { return max(x.r,max(x.g,x.b)); }
float sat(float f) { return clamp(f,0.0,1.0); }
float sq(float f) { return f*f; }
vec3 ray(vec2 st) { return toWorld * vec3((2.0*st-1.0)/focal,-1.0); }
vec3 linearize(vec3 x) {
    // The original stage math is display-referred. Keep its authored look
    // below white and hold on to headroom from additive lights and FX.
    x = clamp(x,0.0,6.0);
    return x*x;
}
vec3 source(vec2 st) { return linearize(textureLod(scene,st,0.0).rgb); }

// Read only surviving, depth-tested particle light. The projected centre
// follows the actor, but hue and power come from this frame, not its name.
vec3 bolts(float z, vec3 normal) {
    vec3 result=vec3(0);
    for (int i=0;i<nBolts;++i) {
        vec3 b=bolt[i].xyz-camera;
        vec3 v=b*toWorld;
        float d=-v.z;
        if (d<2.) continue;
        vec2 centre=.5+.5*v.xy*focal/d;
        if (any(lessThan(centre,vec2(0))) || any(greaterThan(centre,vec2(1)))) continue;
        vec2 local=(uv-centre)*2.*d/focal;
        float r2=dot(local,local);
        vec3 L=b-ray(uv)*z;
        float dist2=dot(L,L);
        if (r2>625. && dist2>1600.) continue;
        float front=abs(textureLod(surface,centre,0.).w);
        if (front>0. && front<d-2.) continue;
        vec3 tint=vec3(0);
        for (int k=0;k<9;++k) {
            vec2 delta=vec2(k%3-1,k/3-1)*focal*(.95/d);
            vec4 e=textureLod(boltSource,centre+delta,0.);
            tint+=min(vec3(2.),max(vec3(0),e.rgb))*(separateBolt?1.:smoothstep(.015,.35,e.a));
        }
        float level=max3(tint);
        if (level<.01) continue;
        vec3 rgb=pow(tint/level,vec3(1.35))*smoothstep(.01,1.8,level)*bolt[i].w;
        // Preserve the texture inside the bolt and taper before the surface
        // in front of it. Both contributions enter the normal bloom chain.
        float halo=.38*exp(-r2*.025)+.105*exp(-r2*.006);
        if (z>0.) halo*=smoothstep(d-2.,d,z);
        halo*=1.-smoothstep(380.,625.,r2);
        float diffuse=max(0.,dot(normal,L)*inversesqrt(dist2+.001));
        float spill=z>0. ? (diffuse*1.38+.05)*sq(sat(1.-dist2/1600.))/(1.+.004*dist2) : 0.;
        result+=rgb*(halo+spill);
    }
    return min(result,vec3(2.0));
}

float shadow(vec3 p) {
    float amount=0.0;
    vec2 stepUV=1./vec2(textureSize(silhouettes,0));
    const vec2 disc[8]=vec2[8](vec2(1,0),vec2(.7071,.7071),vec2(0,1),vec2(-.7071,.7071),
                               vec2(-1,0),vec2(-.7071,-.7071),vec2(0,-1),vec2(.7071,-.7071));
    for (int i=0;i<nCasters;++i) {
        vec3 d=p-caster[i];
        if (d.y>50. || d.y< -85.) continue;
        vec2 q=(d.xz+d.y*vec2(.26,-.29))/112.+.5;
        if (max(abs(q.x-.5),abs(q.y-.5))>.483) continue;
        vec2 t=(q+vec2(i%4,i/4))*vec2(.25,.5);
        // Linear coverage at edges. Divide out the empty samples before
        // testing receiver height, so silhouettes cannot darken a ledge above them.
        float sum=0.;
        for (int j=0;j<9;++j) {
            vec2 offset=(j==8 ? vec2(0) : disc[j]*1.35);
            vec3 h=textureLod(silhouettes,t+offset*stepUV,0.).rgb;
            vec2 ends=h.rg/max(h.b,.0001)-128.;
            float on=smoothstep(.06,1.2,ends.x-d.y);
            float lift=max(0.,-ends.y-d.y);
            float contact=exp2(-lift*.12);
            sum+=h.b*on*(.41+.44*contact)*(1.-smoothstep(26.,74.,lift));
        }
        amount=max(amount,sum/9.);
    }
    return amount;
}

// Small, deterministic contact term. No per-frame noise, history or motion
// vectors. Reject distant geometry across silhouette edges.
float obscurance(vec3 pos, vec3 N, float depth, float radius) {
    float width = min(0.16, radius*focal.y*0.5/depth);
    if (width < pixel.y*1.5) return 1.0;
    vec2 reach = vec2(pixel.x/pixel.y,1.0)*width;
    float occ = 0.0;
    int taps = quality ? 16 : 8;
    vec2 dir = vec2(0.7518, 0.6594);
    for (int i=0; i<taps; ++i) {
        float t = (float(i)+0.55)/float(taps);
        vec2 st = uv + dir * max(vec2(1.5)*pixel, reach*(0.035+t*t));
        dir = mat2(-0.737369,0.67549,-0.67549,-0.737369) * dir;
        float z = abs(textureLod(surface,st,0.0).w);
        vec3 delta = ray(st)*z - pos;
        float r2 = dot(delta,delta);
        float w = max(0.0,1.0-r2/sq(radius));
        occ += max(0.0,(dot(delta,N) - max(0.012,0.00045*depth))*inversesqrt(r2+0.0002)-0.10)*w;
    }
    return clamp(1.0-occ*(2.5/float(taps)),0.42,1.0);
}

// A short secondary ray in camera space. Lateral rays reach nearby robots
// and the arena floor. The environment provides a stable off-screen fallback.
vec4 march(vec3 start, vec3 dir, float z0, bool ground) {
    vec3 origin = start * toWorld;
    vec3 d = dir * toWorld;
    float len = max(0.10, z0*0.002);
    float stepSize = max(0.12,z0*0.0028);
    float last = 0.0;
    for (int i=0; i<22; ++i) {
        vec3 q = origin + d*len;
        if (q.z>-0.01) break;
        vec2 st = 0.5-0.5*focal*q.xy/q.z;
        vec2 edge = min(st,1.0-st);
        if (min(edge.x,edge.y)<0.001) break;
        vec4 hit = textureLod(surface,st,0.0);
        float gap = -q.z-abs(hit.w);
        if (hit.w!=0.0 && last<=0.0 && gap>0.0 && gap<0.16+1.8*stepSize &&
            dot(hit.xyz,dir)<(dot(hit.xyz,hit.xyz)>2.25 ? -0.16 : -0.08) && (!ground || hit.w<0.0)) {
            float confidence = smoothstep(0.01,0.10,min(edge.x,edge.y))*smoothstep(0.14,0.7,len);
            confidence *= 1.0-smoothstep(9.0,55.0,len);
            if (debugView==4)
                return vec4(hit.w<0. ? vec3(1,0,0) : vec3(0,1,1),confidence);
            vec2 dx = vec2(pixel.x,0.0)*1.6;
            vec2 dy = vec2(0.0,pixel.y)*1.6;
            vec3 c = (source(st)*2.0+source(st+dx)+source(st-dx)+source(st+dy)+source(st-dy))/6.0;
            return vec4(min(c,vec3(3.0)),confidence);
        }
        last = gap;
        len += stepSize;
        stepSize *= 1.19;
    }
    return vec4(0);
}
float lobe(float noH,float alpha) {
    float a2 = alpha*alpha;
    float s = noH*noH*(a2-1.0)+1.0;
    return a2/max(0.0001,3.141593*s*s);
}
vec3 probe(vec3 r) {
    vec3 tint = mix(vec3(0.045,0.030,0.026),vec3(0.19,0.27,0.42),sat(0.6+r.y));
    vec3 env = hasCube ? linearize(textureLod(radiance,r,0.0).rgb) : tint;
    // Broad softbox above, cool strip low on the opposite side. Their
    // Fresnel response shapes curved metal even in dark, baked arenas.
    float band = exp(-sq((r.y-0.46)/0.15)) * sat(0.4-r.x);
    float edge = exp(-sq((r.y+0.04)/0.055))*sat(r.x+0.2);
    return 0.88*env + tint*0.30 + vec3(1.30,1.12,0.91)*band + vec3(0.61,0.84,1.23)*edge;
}
)glsl"
#include "relit_coat.h"
#include "relit_scene_rays_glsl.h"
R"glsl(

void main() {
    vec4 g = texture(surface,uv);
    // Evaluate the normal footprint before any divergent material branch.
    float variance = 0.;
    if (coatStrength>0.) {
        vec3 dx=dFdx(g.xyz), dy=dFdy(g.xyz);
        variance=min(.08,(dot(dx,dx)+dot(dy,dy))*.333333);
    }
    vec4 inputScene=textureLod(scene,uv,0.0);
    vec3 base=linearize(inputScene.rgb);
    float localEnergy=smoothstep(0.14,1.26,inputScene.a);
    // Feed incandescent additive textures to the spatial bloom pyramid.
    // Preserve hue at high power and avoid lifting the opaque material.
    vec3 sourceFX=texture(boltSource,uv).rgb;
    if (separateBolt && optics) {
        float peak=max3(sourceFX);
        base+=min(vec3(2.6),sourceFX*.92)*smoothstep(.10,.85,peak);
    }
    if (debugView==7) { lit=vec4(vec3(texture(scene,uv).a),1); return; }
    if (debugView==1) { lit=vec4(g.w<0.0 ? vec3(1.0) : vec3(0),1); return; }
    if (debugView==2) { lit=vec4(g.xyz*(dot(g.xyz,g.xyz)>2.25 ? 0.25 : 0.5)+0.5,1); return; }
    float z = abs(g.w);
    float normalLength = length(g.xyz);
    if (z < 0.001 || normalLength<0.01) {
        lit=(debugView==4 || debugView>=9) ? vec4(0) : vec4(base+bolts(z,vec3(0)),localEnergy);
        return;
    }
    // Decode the opaque material tags without renormalizing the
    // existing half-precision coverage of other surfaces.
    float coverage=min(normalLength,1.0);
    vec3 P = ray(uv)*z;
    vec3 V = normalize(-P), N = g.xyz/normalLength, R = reflect(-V,N);
    float nv = sat(dot(N,V));
    bool robot = g.w<0.0;
    if (debugView==4 || debugView>=9) {
        vec4 hit = vec4(0);
        if (robot && quality && reflections) {
            vec3 origin=camera+P+N*.33;
            if (arenaRayNodes==0 && debugView==4) hit=march(P+N*(0.025+z*0.0006),R,z,false);
            if (arenaRayNodes>0) {
                vec3 direction=reflect(-V,polishNormal(N,z,min(base,vec3(1))));
                vec3 inv=safeInverse(direction);
                GeometryHit arena=emptyHit(), fighter=arena;
                traceGeometry(arenaRays,arenaRayNodes,origin,direction,inv,1,arena);
                traceGeometry(fighterRays,fighterRayNodes,origin,direction,inv,2,fighter);
                if (debugView==10) {
                    GeometryHit solid=fighter.distance<arena.distance ? fighter : arena;
                    vec2 where;
                    float visible=solid.type>0 ? reflectionVisibility(origin+direction*solid.distance,solid.type,where) : 0.;
                    hit=vec4(offscreenEmission(origin,direction,solid)*(1.-visible),1);
                } else if (debugView==4) {
                    if (arena.type<0 || fighter.type<0) hit=vec4(1,0,1,1);
                    else if (fighter.type==2 && fighter.distance<arena.distance) hit=vec4(1,0,0,1);
                    else if (arena.type==1) hit=vec4(0,1,1,1);
                } else if (arena.type==1 && fighter.type==2) {
                    hit=fighter.distance<arena.distance ? (fighter.fighter==1 ? vec4(1,0,0,1) : vec4(1,1,0,1)) : vec4(0,1,1,1);
                }
            }
        }
        lit=vec4(hit.rgb*hit.a,1);
        return;
    }
    float detail = 1.0-smoothstep(115.0,460.0,z);
    float ao = obscurance(P,N,z,mix(3.5,1.65,float(robot)));
    ao = mix(1.0,ao,detail);
    if (debugView==3) { lit=vec4(vec3(ao),1); return; }
    // Lift out additive energy before any contact darkening. An emissive
    // sprite drawn over a dark object must not inherit all of its shadow.
    float bright = max3(base);
    float opaque = 1.0-smoothstep(0.85,2.4,bright);
    vec3 body = min(base,vec3(1.0));
    vec3 colour = base*mix(1.0,ao,opaque);
    vec3 bounce = vec3(0);
    vec3 refl = vec3(0);
    if (robot) {
        float metal = smoothstep(0.015,0.46,bright);
        vec3 paint = body/(max3(body)+0.035);
        vec3 tint = mix(vec3(1),paint,(0.52+0.23*paintAmount)*metal);
        // Retain the paint's chroma and relief under broad reflected light.
        // Keep the narrow specular lobe independent of this fill.
        float enamel = smoothstep(0.015,0.18,max3(body)-min(body.r,min(body.g,body.b)));
        vec3 pigment = mix(vec3(dot(body,Y)),body,1.0+0.18*enamel);
        colour += (pigment-body)*ao*opaque*coverage*paintAmount;
        // Preserve painted panels and near-black gaps in the original skin.
        float facing = 0.65+0.40*sat(N.y*0.68+0.44)+0.18*nv;
        vec3 litBody = body*facing + vec3(0.012,0.015,0.023)*sat(N.y+0.75);
        colour += (litBody-body)*ao*opaque*coverage;
        vec3 armorLight = vec3(0);
        if (reflections) {
            vec3 env = probe(R);
            if (arenaRayNodes>0 && armorReflections>0.) {
                vec3 origin=camera+P+N*.33;
                vec3 polishedRay=reflect(-V,polishNormal(N,z,body));
                GeometryHit hit=sceneGeometry(origin,polishedRay,false);
                armorLight=hit.type==0 ? env : vec3(0);
                float visible=0.;
                if (hit.type>0) {
                    vec3 light=geometryRadiance(origin+polishedRay*hit.distance,hit,visible);
                    armorLight=mix(light,env,.13*smoothstep(1100.,1950.,hit.distance));
                }
                if (visible<.98) armorLight+=offscreenEmission(origin,polishedRay,hit)*(1.-visible);
            } else {
                vec4 hit = quality ? march(P+N*(0.025+z*0.0006),R,z,false) : vec4(0);
                env=mix(env,min(hit.rgb,vec3(4.0)),0.83*sat(hit.a));
                armorLight=env;
            }
            float fresnel = pow(1.0-nv,4.0);
            vec3 f = mix(tint*(0.07+0.22*metal),vec3(0.68),fresnel);
            refl = f*env*(0.43+0.57*ao)*(1.0-0.44*paintAmount*(1.0-fresnel));
            vec3 key = normalize(vec3(-0.53,0.86,0.38));
            float keySpec = lobe(sat(dot(N,normalize(key+V))),0.20);
            refl += vec3(1.0,0.94,0.78)*keySpec*sat(dot(N,key))*0.075*tint;
            refl += vec3(0.10,0.14,0.20)*fresnel*sat(N.y+0.72);
        }
        // Dark insets in painted metal scatter little of the sky.
        if (optics) {
            float material=smoothstep(.012,.14,bright);
            refl*=mix(.16,.93,material);
            colour-=min(colour,vec3(.008,.012,.019))*(1.-material)*opaque*coverage;
        }
        colour += refl*opaque*coverage;
        if (coatStrength>0. && reflections) {
            float clean = 1.-smoothstep(.01,.16,max3(sourceFX));
            float weight = coatStrength*clean*opaque*smoothstep(.68,.98,coverage);
            float authored = hasPaintMask ? texelFetch(paintMask,ivec2(gl_FragCoord.xy),0).r : 0.;
            colour = mix(colour,layeredPaint(colour,body,R,nv,ao,variance,enamel,authored),weight);
        }
        if (armorReflections>0. && reflections && max3(sourceFX)<=0.) {
            float weight = armorReflections*opaque*smoothstep(.83,.995,coverage);
            vec2 authored = hasArmorPaint ? texelFetch(paintMask,ivec2(gl_FragCoord.xy),0).rg : vec2(0);
            colour = mix(colour,polishedArmor(colour,body,armorLight,nv,ao,enamel,authored),weight);
        }
    } else if (reflections && quality && N.y>0.86 && nv<0.82 && detail>0.0) {
        float wet = (0.045+0.21*pow(1.0-nv,3.0))*detail*smoothstep(0.86,0.99,N.y);
        if (arenaRayNodes>0 && normalLength>1.5) {
            vec3 origin=camera+P+N*.33;
            GeometryHit hit=sceneGeometry(origin,R,true);
            if (hit.type==2) {
                float faceWet=wet*(1.-smoothstep(140.,320.,hit.distance));
                float visible;
                colour=mix(colour,geometryRadiance(origin+R*hit.distance,hit,visible),faceWet*1.75*opaque*ao);
            }
        } else {
            vec4 hit=march(P+N*0.065,R,z,true);
            colour=mix(colour,hit.rgb,wet*hit.a*opaque*ao);
        }
    }

    if (nCasters>0 && !robot && N.y>.55 && z<930.) {
        float falloff=smoothstep(.55,.95,N.y)*(1.-smoothstep(650.,930.,z));
        float shade=shadow(camera+P)*falloff*contactStrength*opaque;
        colour*=1.-shade;
    }

    // Read the same authored effect lights as the projectors. Use their
    // colour, envelope and position for a soft, local moving highlight.
    for (int i=0; i<nLights; ++i) {
        vec3 L = lights[i].xyz-(camera+P);
        float d2 = max(dot(L,L),0.001);
        float f = sat(1.0-d2*lights[i].w);
        L *= inversesqrt(d2);
        float nl = sat(dot(N,L));
        float nh = sat(dot(N,normalize(L+V)));
        float a = robot ? 0.22 : 0.39;
        float spec = lobe(nh,a)*(robot ? 0.25 : 0.065);
        vec3 flux = energy[i].rgb*(f*f)/(1.0+d2*0.012);
        bounce += flux * (nl*(0.09+0.52*body+spec)+0.023);
        if (energy[i].w>0.) {
            // A large fireball's core is an opaque, animated mesh. Let
            // its lit ridges stay bright even when the normal faces out.
            float nearField=sq(sat(1.-d2/8100.));
            float ridge=(1.-smoothstep(625.,2025.,d2))*smoothstep(.38,.98,bright);
            vec3 radiance=energy[i].rgb*energy[i].w;
            bounce+=radiance*nearField*(.19*nl+.036)*(.32+body);
            if (!robot) colour+=radiance*(ridge*.64)*body;
        }
    }
    colour += bounce * ao + bolts(z,N);
    if (debugView==5) colour = refl;
    if (debugView==6) colour = bounce;
    lit=vec4(max(colour,vec3(0)),localEnergy);
}
)glsl";

// 13-tap low pass at the first level, followed by 5-tap downsampling.
// The bright pass operates in linear light. Both broad and tight radii are
// regenerated every frame so that fast projectiles cannot leave ghost images.
constexpr auto down = R"glsl(#version 410 core
in vec2 uv;
layout(location=0) out vec4 rgb;
layout(location=1) out vec4 farColour;
uniform sampler2D image, focusMask;
uniform bool skyline;
uniform sampler2D citySurface;
uniform float practiceLamps;
uniform vec3 camera;
uniform vec2 focal;
uniform mat3 toWorld;
uniform float cityLight;
// Illumination lives on the towers, independent of camera orientation.
// The broad panels tint the existing texture. Sparse, hot rows feed
// the lens in linear space instead of drawing discs over the result.
float windowHash(vec3 p) {
    vec3 q=fract(p*vec3(.1031,.1030,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
vec3 cityWindows(vec3 body,vec3 p,vec3 n,vec2 mask) {
    float available=1.-mask.r;
    if (mask.g<.2 || available<.03) return body;
    vec3 cell=p*vec3(1./32.,1./22.,1./32.);
    vec3 id=floor(cell);
    float h=windowHash(id), energy=windowHash(id.zxy+vec3(17.,3.,1.));
    float s=max(body.x,max(body.y,body.z));
    float lamp=smoothstep(.17,.64,s);
    float peak=smoothstep(.45,1.15,s);
    float band=abs(fract(cell.y)-.52);
    float row=1.-smoothstep(.082,.19,band);
    // Keep three complementary neighbourhoods with distinct intensities.
    float block=windowHash(floor(p*vec3(.006,.010,.006)));
    vec3 neon=block<.50 ? vec3(.021,.64,1.48) : block<.78 ?
              vec3(1.46,.034,.53) : vec3(1.33,.59,.086);
    float led=row*smoothstep(.67,.92,h)*(.15+.85*energy);
    vec3 night=body*vec3(.118,.168,.32)+vec3(.002,.003,.011);
    vec3 warm=vec3(1.,.52,.155);
    vec3 sign=neon*((.114+3.3*led)*lamp+led*(.33+1.1*s));
    vec3 c=night+sign+mix(warm,neon,.51)*lamp*.072+body*peak*(1.2+.48*lamp);
    if (mask.g<.75) {
        c=body*vec3(.91,.75,.55)+warm*(lamp*.23+led*.43+peak*.21);
    }
    float a=cityLight*smoothstep(.09,.31,available)*(1.-smoothstep(.74,.94,abs(n.y)));
    return mix(body,c,min(a,1.))+max(a-1.,0.)*sign;
}


vec4 backdrop(ivec2 p) {
    p=min(p,textureSize(image,0)-1);
    vec2 mask=texelFetch(focusMask,p,0).rg;
    float available=1.0-mask.r;
    float w=smoothstep(0.0,0.25,available);
    vec3 c=texelFetch(image,p,0).rgb;
    // Colour the lens input only. The independent emergency lights,
    // bloom, UI and any protected foreground recipients keep their light.
    if (cityLight>0. && mask.g>.2 && available>.03) {
        vec4 g=texelFetch(citySurface,p,0);
        vec2 st=(vec2(p)+.5)/vec2(textureSize(image,0));
        vec3 P=(toWorld * vec3((2.*st-1.)/focal,-1.))*g.w;
        if (g.w>0.) c=cityWindows(c,camera+P,dot(g.xyz,g.xyz)>2.25 ? g.xyz*.5 : g.xyz,mask);
    }
    // Distant lamps are tiny relative to a pixel. Give the brightest
    // samples radiance before the aperture integrates them. Do not
    // change the coverage channel or borrow from an excluded silhouette.
    float y=dot(c,vec3(.2126,.7152,.0722));
    float m=max(c.r,max(c.g,c.b));
    vec3 bright=max(vec3(0),c-vec3(y)*.60);
    vec3 lamp=bright*(1.85*smoothstep(.39,1.25,m))/(1.0+.64*m);
    return vec4((c+lamp)*w,w);
}
uniform vec2 texel;
uniform bool first;
vec4 readAt(float x, float y) {
    vec2 at=uv+texel*vec2(x,y);
    vec4 fetched = texture(image,at);
    if (!first) return fetched;
    vec3 c=fetched.rgb;
    float b = max(c.x,max(c.y,c.z));
    float t = max(b-0.82,0.0)+0.17*smoothstep(0.48,1.12,b);
    if (practiceLamps>0.) {
        ivec2 size=textureSize(citySurface,0);
        vec4 g=texelFetch(citySurface,clamp(ivec2(at*vec2(size)),ivec2(0),size-1),0);
        float tag=dot(g.xyz,g.xyz);
        // The authored ceiling bulbs feed every bloom radius. The dimmer
        // panel housing retains its original shading in the scene image.
        if (g.w>0. && tag>1.68 && tag<2.03)
            t+=practiceLamps*.92*smoothstep(.37,.89,b);
    }
    return vec4(c*(min(t,6.0)/max(b,0.001)),fetched.a);
}
void main() {
    vec4 s = readAt(0,0)*4.0;
    s += readAt(-1,-1)+readAt(-1,1)+readAt(1,-1)+readAt(1,1);
    if (first) {
        s += readAt(-2,0)+readAt(2,0)+readAt(0,-2)+readAt(0,2);
        s += (readAt(-2,-2)+readAt(2,-2)+readAt(-2,2)+readAt(2,2))*0.5;
        s *= 1.0/14.0;
    } else s *= 0.125;
    rgb=s;
    if (first && skyline) {
        ivec2 p=ivec2(gl_FragCoord.xy)*2;
        farColour=0.25*(backdrop(p)+backdrop(p+ivec2(1,0))+
                        backdrop(p+ivec2(0,1))+backdrop(p+ivec2(1,1)));
    }
}
)glsl";

constexpr auto finish = R"glsl(#version 410 core
in vec2 uv;
out vec4 rgb;
uniform sampler2D lighting, surface, blur0, blur1, blur2, blur3, authored, emission;
uniform bool hasEmission, trainingRoom, nativeLens;
uniform float diffusion;
uniform sampler2D blur4, blur5, blur6;
uniform float effectAmount, dof;
uniform sampler2D focusMask, farColour;
uniform vec2 pixel, projDepth;
uniform int debugView;
uniform bool singleSample;
uniform float bloom, exposure, ceiling;
const vec3 Y=vec3(0.2126,0.7152,0.0722);
float luma(vec3 v) { return dot(v,Y); }
vec3 readAt(vec2 p) { return texture(lighting,p).rgb; }
#ifdef CITY_DECK
)glsl"
#include "relit_deck.h"
R"glsl(
#endif
#ifdef REFERENCE_GRADE
)glsl"
#include "relit_grade.h"
R"glsl(
vec3 sharpen(vec3 c,bool grade,bool fighter) {
#else
vec3 sharpen(vec3 c) {
#endif
    vec3 a=readAt(uv-vec2(pixel.x,0)), b=readAt(uv+vec2(pixel.x,0));
    vec3 d=readAt(uv-vec2(0,pixel.y)), e=readAt(uv+vec2(0,pixel.y));
    float hi=max(max(luma(a),luma(b)),max(luma(d),luma(e)));
    float lo=min(min(luma(a),luma(b)),min(luma(d),luma(e)));
    float span=hi-lo;
    float k=1.0-smoothstep(0.03,0.30,span);
    vec3 diff=c-0.25*(a+b+d+e);
    vec3 v=c+clamp(diff,-0.055,0.055)*0.32*k;
#ifdef REFERENCE_GRADE
    if (grade) v+=referenceDetail(c,diff,span,fighter);
#endif
    // Short directional edge integration on the lower-cost 1x path.
    if (singleSample && span>max(0.024,0.16*hi)) {
        vec2 g=vec2(luma(d)-luma(e),luma(b)-luma(a));
        vec2 axis=g*pixel*(0.70/max(0.0005,max(abs(g.x),abs(g.y))));
        vec3 edge=0.5*(readAt(uv-axis)+readAt(uv+axis));
        if (luma(edge)>=lo && luma(edge)<=hi) v=mix(v,edge,0.60);
    }
    return max(vec3(0),v);
}
// A fixed aperture in linear light, before the interface. Each bilinear
// lookup carries its own coverage. An occluding silhouette contributes
// nothing to either the numerator or denominator, even at high resolution.
vec3 horizon(vec3 sharp) {
    vec2 mask=texelFetch(focusMask,ivec2(gl_FragCoord.xy),0).rg;
    float amount=1.0-mask.r;
    // The stepped glass pyramid sits well in front of the skyline.
    // Keep its window frames visible at the wide skyline apertures.
    if (mask.g>.4 && mask.g<.6) amount*=.39;
    if (amount<=0.0) return sharp;
    float aperture=max(0.0,dof-1.0);
    float radius=(1.95 + 3.30*aperture + .98*aperture*aperture)*amount/(720.0*pixel.y);
    float strength=min(dof,1.0)*smoothstep(0.0,1.3,radius);
    // Half-resolution prefilters avoid sparkle and tap gaps when the
    // aperture spans dozens of pixels on a high-density display.
    vec2 full=vec2(textureSize(farColour,0))*2.0;
    vec2 at=gl_FragCoord.xy/full;
    float lod=max(0.0,log2(radius*.219));
    // A sunflower spiral fills the disc without repeating rows of
    // pinpricks on bright lamps. Use the outer taps to check edge support.
    vec4 total=vec4(0.);
    float border=0.0;
    vec2 spoke=vec2(1.,0.);
    const mat2 stepper=mat2(-.737368878,.675490294,-.675490294,-.737368878);
    for (int i=0;i<30;++i) {
        float r=sqrt((float(i)+.5)/30.);
        vec2 d=spoke/full;
        total+=textureLod(farColour,at+d*radius*r,lod);
        if (i<8) border+=textureLod(farColour,at+d*max(3.0,radius*1.3),lod+.20).a;
        spoke=stepper*spoke;
    }
    float valid=.68*total.a/30.+.32*border/8.0;
    // Wide apertures should still work on buildings seen through a gap.
    float coverage=mix(smoothstep(.56,.97,valid),smoothstep(.12,.77,valid),smoothstep(0.,1.1,aperture));
    return mix(sharp,total.rgb/max(total.a,0.0001),strength*coverage);
}
vec3 mapLight(vec3 c) {
    // Filmic shoulder in max-channel space keeps saturated core colours
    // stable. For extended output the same curve asymptotes to peak white.
    float m=max(c.r,max(c.g,c.b));
    float knee=ceiling>1.01 ? 0.95 : 0.53;
    float head=ceiling-knee;
    float x=max(m-knee,0.0);
    float shoulder=knee+head*x/(x+head);
    c *= (m>knee ? shoulder/max(m,0.0001) : 1.0);
    return mix(c,vec3(min(ceiling,luma(c)*1.16)),0.32*smoothstep(1.1,5.0,m));
}
void main() {
    vec4 g=texture(surface,uv);
    float signedZ=g.w;
    float depth=abs(signedZ);
    gl_FragDepth=depth>0.0 ? clamp(0.5+0.5*(-projDepth.x+projDepth.y/depth),0.0,1.0) : 1.0;
    vec3 src=readAt(uv);
    if (debugView==8) {
        vec3 plume=texture(emission,uv).rgb;
        rgb=vec4(max(plume.x,max(plume.y,plume.z))/5.0,texture(blur3,uv).a,texture(authored,uv).a/5.0,1.0);
        return;
    }
    if (debugView!=0) { rgb=vec4(sqrt(max(src,vec3(0))),1); return; }
#if defined(REFERENCE_GRADE) || defined(CITY_DECK)
    vec4 fx=texture(authored,uv);
#endif
#ifdef REFERENCE_GRADE
    bool grade=signedZ!=0.0 && ceiling<=1.0;
    vec3 light=sharpen(src,grade && fx.a<=0.0,signedZ<0.0);
#else
    vec3 light=sharpen(src);
#endif
    if (nativeLens) light=src;
    float particleCore=0.;
    if (dof>0.0 && signedZ>0.0) {
        vec3 radiance=texture(emission,uv).rgb;
        particleCore=hasEmission ? smoothstep(.15,.55,max(radiance.r,max(radiance.g,radiance.b))) : 0.;
        if (particleCore<1.) light=mix(horizon(light),light,particleCore);
    }
#ifdef CITY_DECK
    if (g.w>0.0 && dot(g.xyz,g.xyz)>2.25) {
        // Faint effects can lie over the deck without blanking its reflection.
        float keep=1.-smoothstep(.015,.35,fx.a);
        if (keep>0.) light=mix(light,deckFinish(light,g,fx.rgb),keep);
    }
#endif
    vec3 glow=texture(blur0,uv).rgb*0.17 + texture(blur1,uv).rgb*0.22
             +texture(blur2,uv).rgb*0.30 + texture(blur3,uv).rgb*0.31;
    // Carry light beyond the three closest mip levels, including energy
    // from fixtures whose texture would otherwise be clamped at white.
    if (diffusion>0.) {
        vec3 d4=texture(blur4,uv).rgb, d5=texture(blur5,uv).rgb, d6=texture(blur6,uv).rgb;
        vec3 aureole=.405*d4+.243*d5+.69*d6;
        float diffuse=min(aureole.r,min(aureole.g,aureole.b));
        float wide=min(1.,diffuse*1.8);
        float distanceToWhite=1.-smoothstep(.1,1.6,luma(light));
        vec3 air=vec3(.20,.18,.17)*diffuse+min(aureole,vec3(1.))*.055;
        if (trainingRoom) air+=vec3(.47,.44,.43)*(nativeLens?.60:1.)*wide*smoothstep(.018,.18,wide);
        light+=diffusion*air*distanceToWhite*(signedZ<0.?.17:1.);
    }
    light=(light+bloom*glow)*exposure;
    float y=luma(light);
    if (!nativeLens) light=mix(vec3(y),light,1.065);
    light*=mix(vec3(0.94,1.0,1.075),vec3(1.04,1.015,0.965),smoothstep(0.04,0.45,y));
    light=mapLight(max(light,vec3(0.0)));
    // In the original additive pass each channel exposed independently.
    // A max-channel film curve can otherwise turn a yellow core red. Keep
    // the rolloff for reflections and halos. Restore only the marked cores.
#if !defined(REFERENCE_GRADE) && !defined(CITY_DECK)
    vec4 fx=texture(authored,uv);
#endif
    vec3 broad=texture(blur3,uv).rgb;
    float neighborhood=max(broad.x,max(broad.y,broad.z));
    float cloud=smoothstep(0.74,4.25,neighborhood);
    float keepFX=dof>0.0 && signedZ>0.0 ?
        max(particleCore,1.0-min(1.0,dof)*(1.0-texelFetch(focusMask,ivec2(gl_FragCoord.xy),0).r)) : 1.0;
    float core=keepFX*effectAmount*smoothstep(0.15,0.59,fx.a);
    // A broad shower has much more surrounding energy than a thin jet.
    // Give dense clouds a gentler response to keep a readable silhouette.
    float peak=max(fx.r,max(fx.g,fx.b));
    // Additive coverage alone says nothing about the material behind
    // it. If all channels are bright, leave detail to the film curve.
    float floorChannel=min(fx.r,min(fx.g,fx.b));
    float neutrality=floorChannel/max(peak,0.55);
    float lowChroma=smoothstep(0.10,0.44,neutrality);
    float surrounding=smoothstep(0.12,1.05,neighborhood);
    core*=1.0-lowChroma*mix(0.97,1.0,surrounding);
    float gain=mix(1.41,1.0,smoothstep(0.96,1.82,peak));
    gain=mix(gain,0.93,0.54*smoothstep(0.52,2.5,neighborhood));
    vec3 energy=clamp(fx.rgb*gain,0.0,1.0);
    vec3 spark=energy*energy;
    // A per-channel rolloff keeps the tips of a jet bright while
    // leaving some of the original hue and detail in its hottest part.
    vec3 shoulder=1.0-exp(-fx.rgb*fx.rgb*1.65);
    spark=mix(spark,shoulder,0.62*cloud);
    light=mix(light,spark+max(light-spark,vec3(0.0))*0.10,core*(1.0-0.48*cloud));
    if (hasEmission && fx.a>0.04) {
        // Separate the visible particle contribution from the original
        // material, even when a wide stack of effects is nearly white.
        vec3 plume=texture(emission,uv).rgb;
        float energyPeak=max(plume.x,max(plume.y,plume.z));
        float through=keepFX*effectAmount*smoothstep(0.24,1.24,energyPeak);
        vec3 under=clamp(fx.rgb-plume,0.0,1.2);
        // A broad cloud covers the surrounding texels while a thin
        // flame has much less coverage, even at the same peak.
        float density=texture(blur3,uv).a;
        float sheet=smoothstep(0.48,0.98,density);
        float needle=1.0-smoothstep(0.80,0.975,density);
        if (signedZ<0.0) {
            vec3 tint=plume/max(0.65,energyPeak);
            vec3 floorLight=mapLight(under*under+0.06*tint);
            float silhouette=smoothstep(0.18,0.90,length(texture(surface,uv).xyz));
            light=mix(light,floorLight,through*sheet*silhouette*(1.0-needle*smoothstep(1.0,1.9,energyPeak))*0.45);
        }
        // Visible particle energy alone drives this extra highlight.
        // A narrow column gets a white-hot filament with a coloured rim.
        float tip=smoothstep(0.67,1.72,energyPeak)*needle*effectAmount;
        // Compress a channel only as it approaches its own shoulder.
        // This keeps the core and the rim distinct at high radiance.
        vec3 ember=min(plume*plume*1.30,vec3(1.0));
        light+=max(ember-light,vec3(0))*tip*keepFX;
        // Avoid pushing the interior of a dense, hot projectile into
        // the yellow corner of the output gamut. Limit the maximum
        // channel and keep the red/green ratio from the HDR emission.
        if (diffusion>0.) {
            float dense=smoothstep(.53,.94,density);
            float heat=smoothstep(.56,1.5,energyPeak);
            float chroma=1.-min(plume.r,min(plume.g,plume.b))/max(.001,energyPeak);
            vec3 hue=plume/max(energyPeak,.01);
            vec3 fire=hue*hue*(.80+.17*energyPeak/(energyPeak+.95));
            light=mix(light,fire,heat*dense*smoothstep(.4,.93,chroma)*.42*diffusion*keepFX);
        }
    }
    // Blend legacy UI into code values, after the scene's shoulder.
    rgb=vec4(sqrt(light),1.0);
#ifdef REFERENCE_GRADE
    if (grade && !nativeLens) rgb.rgb=referenceColour(rgb.rgb,fx.a,signedZ<0.0);
#endif
}
)glsl";
}  // namespace relit::shader
