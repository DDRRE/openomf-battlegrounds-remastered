// Distant dust layer and low sun on the resolved Desert view. Keep the
// foreground, signed fighter samples and additive effects outside this pass.
R"glsl(
uniform float desertHaze,desertTrim,desertSeams;
vec3 desertSun() { return normalize(vec3(-1.,.107,-.15)); }
bool touchesFighter() {
    vec4 neighbours=min(textureGather(surface,uv-.5*pixel,3),
                        textureGather(surface,uv+.5*pixel,3));
    return any(lessThan(neighbours,vec4(0.)));
}

// Only the raised gold edging on the central stepped stone monument.
// Its sloped faces run from a half-width of 36 at height 111 to 128 at 20.
vec3 desertGilt(vec3 colour,float depth) {
    vec3 p=deckToWorld*vec3((uv*2.-1.)/deckFocal,-1.)*depth;
    vec3 w=deckEye+p;
    vec2 a=abs(w.xz);
    float shell=max(a.x,a.y)+w.y;
    if (w.y<60. || w.y>117. || abs(shell-147.)>7.) return colour;
    float crown=smoothstep(106.,114.,w.y);
    float bevel=1.-smoothstep(8.,19.,abs(a.x-a.y));
    float edge=max(crown,bevel*smoothstep(60.,101.,w.y));
    if (edge<=0.) return colour;
    vec4 mat=texelFetch(authored,ivec2(gl_FragCoord.xy),0);
    if (mat.a>0. || touchesFighter()) return colour;
    // Use the authored yellow channel separation to exclude green
    // inlays and the less saturated sandstone between the ridges.
    float gold=smoothstep(.09,.26,min(mat.r,mat.g)-mat.b)
              *smoothstep(.24,.57,mat.r);
    vec3 ray=normalize(p);
    vec3 delta=ray-desertSun();
    float glint=1./(1.+105.*dot(delta,delta));
    float amount=desertTrim*edge*gold*glint*.78;
    return colour+(1.-colour)*amount*vec3(.98,.78,.34);
}
// Keep the shoulder on the two stone approaches to the center.
float seamReceiver(vec4 g) {
    if (desertSeams<=0. || g.w<=0. || g.w>550. || g.y<.80) return 0.;
    vec3 w=deckEye+deckToWorld*vec3((uv*2.-1.)/deckFocal,-1.)*g.w;
    vec2 a=abs(w.xz);
    float span=smoothstep(200.,270.,a.x)*(1.-smoothstep(520.,610.,a.x));
    span*=1.-smoothstep(155.,225.,a.y);
    if (span<=0. || abs(w.y-17.)>19.) return 0.;
    if (texelFetch(authored,ivec2(gl_FragCoord.xy),0).a>0. || touchesFighter()) return 0.;
    return span*desertSeams;
}
float giltLight(vec3 c) {
    float gold=min(c.r-c.b,1.65*(c.g-c.b));
    return smoothstep(.09,.34,gold)*smoothstep(.20,.46,c.r)
          *(1.-smoothstep(.24,.45,c.b));
}
vec3 desertAir(vec3 colour,float depth) {
    // Hold the background immediately touching a distant fighter. Its
    // first visible pixels can be smaller than the target meter.
    if (touchesFighter()) return colour;
    vec3 ray=deckToWorld*vec3((uv*2.-1.)/deckFocal,-1.);
    vec3 dir=normalize(ray);
    float height=deckEye.y+depth*ray.y;
    float range=depth*length(ray);
    vec3 sun=desertSun();
    vec3 separation=dir-sun;
    float d2=dot(separation,separation);
    float halo=1./(1.+24.*d2);
    // Limit extinction to the warm air pooled between the dunes.
    float basin=1.-smoothstep(15.,390.,height);
    float path=smoothstep(650.,1940.,depth)*smoothstep(650.,2600.,range);
    vec3 dust=mix(vec3(.79,.49,.32),vec3(1.,.78,.49),halo);
    vec3 c=mix(colour,dust,basin*path*.58);
    // Suppress the disc where geometry intercepts the sky ray.
    float sky=smoothstep(3200.,3850.,range)*smoothstep(220.,365.,height);
    float disc=1.-smoothstep(.00048,.00063,d2);
    vec3 glow=vec3(1.,.75,.42)*halo*.40+vec3(1.,.88,.55)*(.72/(1.+460.*d2));
    c+=(1.-c)*glow*sky;
    c=mix(c,vec3(1.,.99,.85),disc*sky);
    return mix(colour,min(c,vec3(1.)),desertHaze);
}
)glsl"
