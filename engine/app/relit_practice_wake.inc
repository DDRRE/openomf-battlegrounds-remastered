R"glsl(
uniform int wakeCount;
uniform vec4 practiceWake[16];
uniform sampler2D surfaceTags;

vec3 practiceFloorWake(vec3 display, float depth) {
    vec3 ray=deckToWorld*vec3((2.*uv-1.)/deckFocal,-1.);
    vec3 receiver=deckEye+ray*depth;
    if (abs(receiver.y)>=4. || ray.y>=0.) return display;
    vec3 here=texelFetch(emission,ivec2(gl_FragCoord.xy),0).rgb;
    float core=max(here.r,max(here.g,here.b));
    if (core>=.5) return display;
    vec3 radiance=vec3(0);
    for (int i=0;i<wakeCount;++i) {
        vec4 bolt=practiceWake[2*i], wake=practiceWake[2*i+1];
        vec3 offset=bolt.xyz-receiver;
        if (offset.y<=0. || offset.y>=58.) continue;
        vec2 travel=wake.xz*3.5;
        float t=clamp(dot(-offset.xz,travel)/max(1.e-5,dot(travel,travel)),0.,1.);
        vec2 radial=offset.xz+travel*t;
        float width=5.+offset.y*.19;
        float radius2=dot(radial,radial)/(width*width);
        if (radius2>=3.2) continue;
        vec3 view=(bolt.xyz-deckEye)*deckToWorld;
        float axial=-view.z;
        if (axial<=2.) continue;
        vec2 centre=.5+.5*view.xy*deckFocal/axial;
        if (any(lessThan(centre,vec2(0))) || any(greaterThan(centre,vec2(1)))) continue;
        vec4 front=textureLod(surface,centre,0.);
        bool direct=front.w==0. || abs(front.w)>=axial-2.;
        // Only the tagged, opaque Pyros shell can cover its own emitter.
        bool shell=front.w>0. && textureLod(surfaceTags,centre,0.).g>.99 && abs(front.w-axial)<33.;
        if (!direct && !shell) continue;
        vec3 tint=direct ? textureLod(emission,centre,0.).rgb : textureLod(authored,centre,0.).rgb;
        float peak=max(tint.r,max(tint.g,tint.b));
        if (peak<=.04) continue;
        float power=wake.w*bolt.w*(1.-smoothstep(26.,58.,offset.y))*
                    (1.-smoothstep(.7,3.2,radius2))*(1.-.75*t)*smoothstep(.04,.65,peak);
        radiance+=power*pow(max(tint,vec3(0))/peak,vec3(1.7));
    }
    return display+(1.-display)*(1.-exp(-.38*radiance))*(1.-smoothstep(.04,.5,core));
}
)glsl"
