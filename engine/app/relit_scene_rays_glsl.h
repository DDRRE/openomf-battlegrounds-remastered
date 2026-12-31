R"glsl(
uniform samplerBuffer arenaRays, fighterRays, emissionRays;
uniform int arenaRayNodes, fighterRayNodes, emissionRayNodes;
uniform sampler2D rayMaterials;

struct GeometryHit { float distance; vec3 colour; int type; vec2 uv; int tile; int fighter; };
GeometryHit emptyHit() { return GeometryHit(1950.,vec3(0),0,vec2(0),-1,0); }

void traceGeometry(samplerBuffer tree, int nodes, vec3 origin, vec3 dir,
                   vec3 inverseRay, int type, inout GeometryHit hit) {
    int index=0;
    for (int steps=0; index<nodes && steps<768; ++steps) {
        vec4 lo=texelFetch(tree,2*index);
        vec4 hi=texelFetch(tree,2*index+1);
        vec3 a=(lo.xyz-origin-vec3(.001))*inverseRay;
        vec3 b=(hi.xyz-origin+vec3(.001))*inverseRay;
        vec3 near=min(a,b), far=max(a,b);
        if (max(max3(near),.24)>min(min(far.x,min(far.y,far.z)),hit.distance)) {
            index=int(lo.w);
            continue;
        }
        ++index;
        int leaf=int(hi.w);
        if (leaf==0) continue;
        int first=2*nodes+5*(leaf/8);
        int end=first+5*(leaf%8);
        for (int i=first; i<end; i+=5) {
            vec4 v0=texelFetch(tree,i);
            vec4 e1=texelFetch(tree,i+1);
            vec4 e2=texelFetch(tree,i+2);
            vec3 q=cross(dir,e2.xyz);
            float det=dot(e1.xyz,q);
            if (abs(det)<.000001) continue;
            vec3 diff=origin-v0.xyz;
            float u=dot(diff,q)/det;
            if (u<0. || u>1.) continue;
            vec3 p=cross(diff,e1.xyz);
            float v=dot(dir,p)/det;
            if (v<0. || u+v>1.) continue;
            float t=dot(e2.xyz,p)/det;
            if (t<=.24 || t>=hit.distance) continue;
            vec4 uvEdges=texelFetch(tree,i+4);
            vec2 uv=vec2(e1.w,e2.w)+uvEdges.xy*u+uvEdges.zw*v;
            vec4 material=texelFetch(tree,i+3);
            hit=GeometryHit(t,material.xyz,type,uv,int(v0.w),int(material.w));
        }
    }
    // An unusually deep traversal must not show a surface we cannot
    // establish as the nearest. Suppress the reflection at that sample.
    if (index<nodes) hit=GeometryHit(0.,vec3(0),-1,vec2(0),-1,0);
}

vec3 safeInverse(vec3 dir) {
    return mix(vec3(-1),vec3(1),greaterThanEqual(dir,vec3(0)))/max(abs(dir),vec3(1.e-7));
}

GeometryHit sceneGeometry(vec3 origin,vec3 dir,bool fighterOnly) {
    GeometryHit hit=emptyHit();
    vec3 inverseRay=safeInverse(dir);
    traceGeometry(fighterRays,fighterRayNodes,origin,dir,inverseRay,2,hit);
    if (!fighterOnly || hit.type==2) traceGeometry(arenaRays,arenaRayNodes,origin,dir,inverseRay,1,hit);
    return hit;
}

vec3 materialRadiance(GeometryHit hit) {
    vec3 material=hit.colour;
    if (hit.tile>=0) {
        vec2 cell=vec2(hit.tile%16,hit.tile/16);
        vec2 coords=(cell*32.+.5+31.*fract(hit.uv))/512.;
        vec3 sampleColour=textureLod(rayMaterials,coords,0.).rgb;
        material=mix(material,sampleColour*sampleColour,.82);
    }
    return material;
}

float reflectionVisibility(vec3 point,int type,out vec2 st) {
    vec3 q=(point-camera)*toWorld;
    st=vec2(.5);
    if (q.z>=-.01) return 0.;
    st=.5-.5*focal*q.xy/q.z;
    vec2 edge=min(st,1.-st);
    if (min(edge.x,edge.y)<.0) return 0.;
    float z=textureLod(surface,st,0.).w;
    if (z==0. || ((z<0.)!=(type==2))) return 0.;
    float error=abs(abs(z)+q.z);
    return (1.-smoothstep(.33,1.6+.004*abs(z),error))*smoothstep(.0,.06,min(edge.x,edge.y));
}

vec3 geometryRadiance(vec3 point,GeometryHit hit,out float visible) {
    vec2 st;
    visible=reflectionVisibility(point,hit.type,st);
    vec3 material=materialRadiance(hit);
    return visible>0. ? mix(material,min(source(st),vec3(3.8)),visible) : material;
}

vec3 offscreenEmission(vec3 origin,vec3 dir,GeometryHit solid) {
    if (solid.type<0 || emissionRayNodes==0) return vec3(0);
    GeometryHit light=emptyHit();
    // The source pass is typically coplanar with its opaque material.
    // Draw-order-sized tolerance lets the overlay be seen without making
    // it a blocker or allowing it through a nearer fighter.
    light.distance=min(light.distance,solid.distance+(solid.type==1 ? .55 : 0.));
    traceGeometry(emissionRays,emissionRayNodes,origin,dir,safeInverse(dir),3,light);
    if (light.type!=3) return vec3(0);
    return min(materialRadiance(light)*1.55,vec3(2.4));
}
)glsl"
