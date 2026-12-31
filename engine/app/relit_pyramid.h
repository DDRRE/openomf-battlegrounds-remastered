// Optional last optical layer for City. Read the current view before world labels.
R"glsl(
uniform sampler2D focusMask, authored;
uniform bool hasFacade;
uniform float pyramidStrength;
uniform vec2 deckFocal;
uniform mat3 deckToWorld;
uniform vec3 deckEye;

float deckHash(vec2 p) {
    vec3 q=fract(p.xyx*vec3(.1031,.11369,.13787));
    q+=dot(q,q.yzx+19.19);
    return fract((q.x+q.y)*q.z);
}
float deckNoise(vec2 p) {
    vec2 a=floor(p), t=fract(p);
    t=t*t*(3.0-2.0*t);
    return mix(mix(deckHash(a),deckHash(a+vec2(1,0)),t.x),
               mix(deckHash(a+vec2(0,1)),deckHash(a+vec2(1)),t.x),t.y);
}

// City FireBuilding. Intersect a vertical slice through the apex.
// The projected square and two diagonal wings survive screen exits.
vec3 deckPyramid(vec3 pos,vec2 axis,float slope,float rough,float grain) {
    vec2 delta=vec2(-472.,473.)-pos.xz;
    float t=dot(delta,axis);
    float x=abs(dot(delta,vec2(-axis.y,axis.x)));
    float y=pos.y+t*slope+(grain-.5)*24.;
    if (t<=0. || x>300. || y<0. || y>270.) return vec3(0.);
    float blur=8.+rough*t;
    float width=.43*(236.-y)*(abs(axis.x)+abs(axis.y));
    float wing=abs(x-.7071*abs(axis.x-axis.y)*(74.+.60*(218.-y)));
    float d=min(x-width,wing-(14.+.2*(218.-y))+max(0.,y-205.)*2.);
    float shape=(1.-smoothstep(-blur,blur,d))*smoothstep(5.,76.,y)
                *(1.-smoothstep(222.,250.,y));
    if (shape<=0.) return vec3(0.);
    float rim=1.-smoothstep(0.,blur*1.35,abs(d+blur*.42));
    vec3 gold=vec3(1.,.39,.064)*(.31+.83*rim);
    // Borrow only from visible architecture in the existing lens buffer.
    // Keep the analytic colour for obstructions and disabled lens passes.
    vec3 q=(vec3(pos.x+t*axis.x,y,pos.z+t*axis.y)-deckEye)*deckToWorld;
    if (hasFacade && q.z<-.001) {
        vec2 st=.5-.5*deckFocal*q.xy/q.z;
        vec2 border=min(st,1.-st);
        float edge=smoothstep(.01,.10,min(border.x,border.y));
        if (edge>0.) {
            vec2 mask=textureLod(focusMask,st,0.).rg;
            // The .44 aperture tag leaves red at or above .56.
            if (abs(mask.g-.5)<.025 && mask.r<.94 && textureLod(surface,st,0.).w>0.) {
                vec3 e=textureLod(image,st,0.).rgb;
                vec3 source=min(e*e,vec3(1.5));
                gold=mix(gold,source,.38*edge*smoothstep(.06,.36,1.-mask.r));
            }
        }
    }
    return shape*gold;
}

vec3 pyramidFinish(vec3 light,vec4 g) {
    vec3 N=normalize(g.xyz);
    vec3 P=deckToWorld*vec3((uv*2.-1.)/deckFocal,-1.)*g.w;
    vec3 pos=deckEye+P, V=normalize(-P);
    float nv=clamp(dot(N,V),0.,1.);
    float plane=smoothstep(.85,.99,N.y)*(1.-smoothstep(.77,.96,nv));
    float eligible=plane*(1.-smoothstep(410.,850.,g.w));
    if (eligible<=.001) return light;

    vec3 R=reflect(-V,N);
    float flatLen=max(.001,length(R.xz));
    vec2 axis=R.xz/flatLen;
    // Bound the full slice before fetching material or evaluating noise.
    // The streak rotates by at most .0035 radians. Grain shifts height
    // by at most 12. Keep a margin on both sides for rounding.
    vec2 delta=vec2(-472.,473.)-pos.xz;
    float margin=.004*length(delta)+.01;
    float t=dot(delta,axis);
    float x=abs(dot(delta,vec2(-axis.y,axis.x)));
    float slope=R.y/flatLen;
    float y=pos.y+t*slope;
    if (flatLen>.001 && (t < -margin || x>300.+margin ||
        abs(y-135.)>148.+margin*abs(slope))) return light;

    vec4 mat=texelFetch(authored,ivec2(gl_FragCoord.xy),0);
    eligible*=1.-smoothstep(.015,.35,mat.a);
    if (eligible<=.001) return light;
    vec3 material=mat.rgb;
    // Leave hot lights and the authored hazard markings on the deck.
    float peak=max(material.r,max(material.g,material.b));
    float stripe=max(material.r-material.g,material.b-max(material.r,material.g));
    eligible*=(1.-smoothstep(.55,.88,peak))*(1.-smoothstep(.065,.13,stripe));
    eligible*=smoothstep(.037,.138,lum(material));
    if (eligible<=.001) return light;

    float footprint=g.w*pixel.y*2./(deckFocal.y*max(nv,.14));
    // Two scales of world-space roughness. Filter the fine term out
    // first in the distance, keeping detail from the actual plate.
    float fine=1.-smoothstep(.14,.72,footprint);
    float mid=1.-smoothstep(.44,1.82,footprint);
    float patchiness=deckNoise(pos.xz*.095);
    float satin=deckNoise(pos.xz*vec2(.72,1.73));
    float grain=deckNoise(pos.xz*vec2(1.97,4.2));
    grain=.5+mix((satin-.5)*mid,grain-.5,fine*.87);
    float streak=(grain-.5)*.005+(patchiness-.5)*.002;
    axis=normalize(axis+vec2(-axis.y,axis.x)*streak);
    float rough=.0037+.006*patchiness+.005*grain;
    float coat=smoothstep(.075,.28,lum(material));
    float wet=eligible*(.08+.92*coat)*(.52+.48*patchiness);
    vec3 gold=deckPyramid(pos,axis,R.y/flatLen,rough,grain);
    float incidence=.35+.65*(1.-nv)*(1.-nv);
    vec3 energy=gold*wet*incidence*(.19+2.07*grain*grain)*pyramidStrength;
    return light+(1.-light)*(energy/(.46+energy));
}
)glsl"
