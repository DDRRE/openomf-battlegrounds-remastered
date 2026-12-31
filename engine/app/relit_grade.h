// GLSL fragment included by relit_shaders.h inside the finish program.
// The scene has its own color response. Menus and the HUD are drawn later.
R"glsl(
uniform float referenceGrade;

// Use the existing four-neighbor footprint, before the aperture. Reduce
// gain at hard silhouettes and bright seams. Do not draw texture on a
// defocused building by sharpening its unfiltered color afterwards.
vec3 referenceDetail(vec3 c,vec3 diff,float span,bool fighter) {
    float y=luma(c);
    if (fighter) {
        // The metal already carries high-frequency reflections. Do not
        // sharpen its specular noise along with the surrounding arena.
        float same=1.0-smoothstep(0.10,0.60,span/(0.24+y));
        float matte=1.0-smoothstep(0.26,0.60,y);
        vec3 scattered=clamp(diff,-0.021,0.116);
        return -(0.26+0.45*matte)*same*scattered*referenceGrade;
    }
    float limit=0.010+0.088*min(y,0.55);
    float same=1.0-smoothstep(0.04,0.36,span/(0.20+y));
    float gain=same*smoothstep(0.004,0.045,y)*(1.0-smoothstep(0.46,0.95,y));
    return vec3(clamp(luma(diff)*2.25,-limit,limit)*gain*referenceGrade);
}

// Display-referred SDR look. Separate a small toe lift from the midtone
// dip and keep the darkest panel gaps dark. Limit the warmth of cool
// surfaces and use less vibrance where the source is already saturated.
vec3 referenceColour(vec3 c,float emission,bool fighter) {
    float y=luma(c);
    float spread=max(max(c.r,c.g),c.b)-min(min(c.r,c.g),c.b);
    float warm=smoothstep(-0.055,0.085,c.r-c.b);
    float mid=smoothstep(0.17,0.41,y)*(1.0-smoothstep(0.46,0.74,y));
    float toe=smoothstep(0.0,0.09,y)*(1.0-smoothstep(0.12,0.29,y));
    float paint=smoothstep(0.20,0.55,spread);
    float level, chroma, tint;
    if (fighter) {
        float high=smoothstep(0.54,0.82,y);
        float seam=smoothstep(0.04,0.17,y)*(1.0-smoothstep(0.18,0.44,y));
        level=y-0.080*mid+0.011*high+0.057*mid*paint-0.050*seam;
        chroma=1.028+0.078*paint;
        tint=0.013*high+0.009*mid+0.004*seam;
    } else {
        float gentle=warm*(1.0-paint)*mid;
        float amber=warm*toe;
        level=y+0.017*toe+0.035*amber-0.092*gentle-0.018*mid;
        chroma=1.19-0.40*gentle+0.34*amber-0.12*paint;
        tint=0.008*toe+0.034*amber+0.024*smoothstep(0.53,0.80,y)+0.004*warm*mid;
    }
    vec3 tinted=vec3(level)+(c-y)*chroma+vec3(1.0,-0.15,-0.62)*tint;
    float weight=referenceGrade*(1.0-smoothstep(0.0,0.08,emission));
    return mix(c,clamp(tinted,0.0,1.0),weight);
}
)glsl"
