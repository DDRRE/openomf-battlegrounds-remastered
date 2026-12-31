// GLSL helper for the opaque fighter pass. Reflected strips use the
// existing world basis. No previous frame, object IDs or noise textures.
R"glsl(
uniform float coatStrength;
uniform float armorReflections;
uniform sampler2D paintMask;
uniform bool hasPaintMask, hasArmorPaint;

float stripResponse(float offset, float width, float variance) {
    float v = width*width + variance;
    return width*inversesqrt(v)*exp(-offset*offset/v);
}

vec3 layeredPaint(vec3 under, vec3 body, vec3 R, float nv, float ao,
                  float variance, float enamel, float authored) {
    // Filter the narrow clear layer separately from the broad metal.
    // Approximate the normal footprint by a Gaussian of equal variance.
    // The original skins have no roughness maps. Saturation is a
    // continuous paint estimate, so broad colored light can bias it.
    float chroma = max3(body)-min(body.r,min(body.g,body.b));
    float paint = smoothstep(.25,.75,chroma/(max3(body)+.045));
    // The lowest nonzero code represents an unpainted texel. Zero
    // means the model has no suitable paint map for this surface.
    if (authored > 0.)
        paint = smoothstep(.055,.43,clamp((authored*255.-1.)/254.,0.,1.));
    float width = mix(.034,.091,paint);
    float horizon = stripResponse(R.y-.17,width,variance);
    float ceiling = stripResponse(R.y-.58,width+.045,variance);
    float edge = stripResponse(dot(R,vec3(.88,0.,-.475)),width+.01,variance);
    float side = smoothstep(-.6,.5,R.x);
    vec3 lighting = mix(vec3(.78,.89,1.),vec3(1.,.85,.59),side)*horizon;
    lighting += vec3(1.,.95,.86)*ceiling*(1.-.64*side);
    lighting += vec3(.55,.79,1.)*edge*smoothstep(-.25,.35,R.y);
    // Reduce diffuse fill at the sides. Leave the darkest seams in shadow.
    float facing = smoothstep(.08,.89,nv);
    float seam = smoothstep(.018,.16,max3(body));
    float F = .04 + .96*pow(1.-nv,5.);
    float gain = (.59+.85*min(F,.65))*mix(.58,1.,ao)*mix(1.,.56,paint);
    // Separate the dark reflected ground from the brighter sky.
    float ground = smoothstep(-.53,.18,R.y);
    float glint = stripResponse(R.y+.42,width*.85,variance);
    lighting += vec3(.44,.72,1.)*glint*(.55+.45*side);
    float support = mix(.0,.38,paint);
    vec3 diffuse = under*mix(mix(.44,.98,facing)*mix(.56,1.,ground),1.,support);
    vec3 steel = mix(vec3(1.),body/(max3(body)+.02),.46*enamel);
    return diffuse + lighting*steel*gain*seam;
}

vec3 polishedArmor(vec3 under, vec3 body, vec3 radiance, float nv, float ao,
                   float enamel, vec2 authored) {
    // Metallic paint tints the broader reflection. The clear surface above
    // it still gives a light-coloured highlight at grazing angles.
    float painted = authored.x > 0. ? smoothstep(.025,.56,authored.x) : enamel;
    float level=max3(body);
    float seam = smoothstep(.016,.125,level);
    float fresnel = pow(1.-nv,5.);
    vec3 pigment = body/(level+.015);
    float gold=smoothstep(.12,.47,pigment.r-pigment.b)*smoothstep(.09,.30,pigment.g-pigment.b)
              *smoothstep(-.08,.12,pigment.r-pigment.g);
    if (authored.x>0.) gold=authored.y;
    vec3 bare=vec3(.64,.71,.81);
    vec3 paintedMetal=mix(vec3(.16)+.29*pigment,vec3(.98,.59,.16),gold);
    vec3 f0=mix(bare,paintedMetal,painted);
    vec3 fresnelColor=mix(f0,vec3(.97,.98,1.),fresnel);
    // Preserve the dark end of the reflected range and reserve white for
    // bright sources. This is a display response to the older baked maps.
    float contrast=mix(.60,1.78,smoothstep(.10,.63,max3(radiance)));
    vec3 reflected=min(radiance*contrast,vec3(3.8))*fresnelColor*mix(.40,1.,ao);
    reflected+=max(vec3(0),radiance-vec3(.30))*(.14+.25*fresnel)*gold;
    vec3 diffuse=under*mix(.24,mix(.53,.13,gold),painted)*(1.-.55*fresnel);
    return mix(under,diffuse+reflected,seam);
}

float panelHeight(vec2 st,float z,float fallback) {
    float neighbour=textureLod(surface,st,0.).w;
    if (neighbour>=0. || abs(neighbour+z)>max(1.,z*.012)) return fallback;
    return smoothstep(.035,.32,max3(source(st)));
}

vec3 polishNormal(vec3 n,float z,vec3 body) {
    // A shallow bevel at a recess in the original paint texture. Check
    // signed depth before using adjacent pixels, so silhouettes stay put.
    float height=smoothstep(.035,.32,max3(body));
    vec2 span=pixel*2.4;
    vec2 dx=vec2(span.x,0),dy=vec2(0,span.y);
    vec2 slope=vec2(panelHeight(uv-dx,z,height)-panelHeight(uv+dx,z,height),
                    panelHeight(uv-dy,z,height)-panelHeight(uv+dy,z,height));
    vec3 bend=toWorld*vec3(slope,0.);
    return normalize(n+.19*(bend-n*dot(bend,n)));
}
)glsl"
