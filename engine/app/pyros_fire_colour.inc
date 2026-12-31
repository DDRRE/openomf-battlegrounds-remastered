R"glsl(
uniform float pyros_fire_colour;
vec3 gradePyrosFire(vec3 colour) {
    // The two animated material stages already contain the fire's motion.
    // Use their combined intensity for hot filaments and dark troughs.
    float heat=dot(colour,vec3(.29,.59,.12));
    vec3 ember=vec3(.45,.035,.004);
    vec3 gold=vec3(1.22,.98,.035);
    vec3 hot=vec3(2.55,2.17,1.30);
    vec3 flame=mix(ember,gold,smoothstep(.19,.66,heat));
    flame=mix(flame,hot,smoothstep(.63,.98,heat));
    return mix(colour,flame,pyros_fire_colour);
}
vec3 gradePyrosParticles(vec3 colour, bool fireball) {
    float peak=max(colour.r,max(colour.g,colour.b));
    float gold=smoothstep(.12,.35,colour.g/max(colour.r,.001)) *
        (1.-smoothstep(.30,.64,colour.b/max(colour.r,.001)));
    // Keep orange at the edge and put the gold in the hot plume.
    vec3 flame=vec3(colour.r,mix(colour.g,colour.r,.26*gold*smoothstep(.18,.74,peak)),
                    colour.b*(1.-.28*gold));
    // A regular fireball is several additive layers. Roll off each source
    // before accumulation so there is still detail below the display limit.
    if (fireball) {
        float hot=smoothstep(.40,.94,peak);
        flame=mix(flame*vec3(1.,.78,.63),flame*vec3(1.,1.09,1.17),hot);
        flame/=1.+1.18*max(0.,peak-.18);
    }
    return mix(colour,flame,pyros_fire_colour);
}
)glsl"
