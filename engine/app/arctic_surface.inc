R"glsl(
vec3 arcticSkyLight(vec3 direction) {
    float height = smoothstep(-.025, .43, direction.y);
    vec3 sky = mix(vec3(.39,.61,.73), vec3(.064,.22,.36), height);
    vec3 sun = normalize(vec3(-.89,.045,-.45));
    float warmRidge = pow(max(dot(direction,sun),0.), 10.) *
                      (1.-smoothstep(.045,.24,abs(direction.y)));
    return mix(sky, vec3(.92,.57,.35), .69*warmRidge);
}

float arcticHash(vec2 cell) {
    vec3 p = fract(cell.xyx*vec3(.1031,.11369,.13787));
    p += dot(p,p.yzx+19.19);
    return fract((p.x+p.y)*p.z);
}

float arcticNoise(vec2 position) {
    vec2 cell = floor(position), weight = fract(position);
    weight = weight*weight*(3.-2.*weight);
    return mix(mix(arcticHash(cell),arcticHash(cell+vec2(1,0)),weight.x),
               mix(arcticHash(cell+vec2(0,1)),arcticHash(cell+vec2(1)),weight.x),weight.y);
}

vec3 arcticSky(vec3 authored, vec3 direction) {
    // Directional fields stay fixed through a camera turn and agree between views.
    float across = dot(direction.xz,vec2(.45,-.89));
    float along = dot(direction.xz,vec2(.89,.45));
    vec2 field = vec2(across+.33*direction.y, direction.y+.28*along)*vec2(11.2,18.4);
    float cover = .62*arcticNoise(field)+.26*arcticNoise(field*2.21+vec2(3.2,1.1))+
                  .12*arcticNoise(field*4.63+vec2(7.1,5.3));
    float bank = smoothstep(.36,.59,cover);
    float scatter = smoothstep(.39,.58,cover)*(1.-smoothstep(.56,.77,cover));
    vec3 sky = arcticSkyLight(direction);
    sky = sky*(1.-.61*bank)+scatter*0.22*sky;
    // Join the authored waterline instead of painting over its horizon fog.
    return mix(authored, sky, smoothstep(-.024,.13,direction.y)*.91);
}

vec3 arcticIce(vec3 authored, vec3 position, vec3 normal, vec3 eye) {
    float level = dot(authored,vec3(.23,.55,.22));
    vec3 N = normal*inversesqrt(max(dot(normal,normal),1e-8));
    vec3 V = normalize(eye-position);
    float up = smoothstep(.79,.98,N.y);
    float frost = smoothstep(.34,.71,level);
    float edge = 1.-clamp(dot(N,V),0.,1.);
    float grazing = edge*edge*edge;
    float patches = arcticNoise(position.xz*.042);
    float wet = up*(1.-.91*frost)*smoothstep(.18,.82,patches);
    vec3 ice = mix(authored*vec3(.59,.71,.86),authored,frost);
    vec3 reflectedSky = arcticSkyLight(reflect(-V,N));
    // The coarse variation follows the plate. Its original texture carries the fine detail.
    return mix(authored,ice,up)+wet*(.048+.46*grazing)*reflectedSky;
}
)glsl"
