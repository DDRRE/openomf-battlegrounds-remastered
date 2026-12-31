#pragma once

namespace relit::shader {

// Camera motion on opaque arena geometry. Moving fighters and additive
// effects have no reliable previous position in this pass.
constexpr auto motion = R"glsl(#version 410 core
in vec2 uv;
out vec4 colour;
uniform sampler2D lighting, surface, emission;
uniform mat4 previousVP;
uniform mat3 toWorld;
uniform vec3 eye;
uniform vec2 focal, projDepth;
uniform float shutter;

float peak(vec3 c) { return max(c.r, max(c.g,c.b)); }
bool opaque(vec4 g) { return g.w > 1.0 && g.w < 65000.0 && dot(g.xyz,g.xyz) > 0.8; }

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 g = texelFetch(surface,p,0);
    float depth = abs(g.w);
    gl_FragDepth = depth <= 0.0 ? 1.0 : clamp(0.5*(1.0-projDepth.x+projDepth.y/depth),0.0,1.0);
    colour = texelFetch(lighting,p,0);
    if (!opaque(g) || peak(texelFetch(emission,p,0).rgb) > 0.008) return;
    vec3 pos = eye + toWorld * vec3((2.0*uv-1.0)/focal,-1.0) * g.w;
    vec4 previous = previousVP * vec4(pos,1.0);
    if (previous.w < 1.0) return;
    ivec2 extent = textureSize(lighting,0);
    vec2 span = (0.5 + 0.5*previous.xy/previous.w - uv) * vec2(extent) * shutter;
    float len = length(span);
    if (len < 0.75) return;
    span *= min(1.0, clamp(10.0*float(extent.y)/720.0,4.0,18.0)/len);

    vec3 sum = colour.rgb;
    float total = 1.0;
    vec3 n = normalize(g.xyz);
    ivec2 used = p;
    for (int i=1; i<=4; ++i) {
        ivec2 q = p + ivec2(round(span * (0.25*float(i))));
        if (q == used) continue;
        if (any(lessThan(q,ivec2(0))) || any(greaterThanEqual(q,extent))) break;
        vec4 tap = texelFetch(surface,q,0);
        if (!opaque(tap) || abs(tap.w-g.w) > max(0.8,0.045*g.w) ||
            dot(n,normalize(tap.xyz)) < 0.92 || peak(texelFetch(emission,q,0).rgb) > 0.008) break;
        float weight = 1.0 - 0.17*float(i);
        sum += weight * texelFetch(lighting,q,0).rgb;
        total += weight;
        used = q;
    }
    colour.rgb = mix(colour.rgb,sum/total,smoothstep(0.75,2.0,len));
}
)glsl";

}  // namespace relit::shader
