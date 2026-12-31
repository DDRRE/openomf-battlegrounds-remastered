// Optional GLSL fragment for the City fighting surface. Directions and
// fixture coordinates are world-relative. Only current-frame inputs.
R"glsl(
uniform float deckStrength;
uniform bool hasSkyline;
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

// An elongated reflection lobe for a finite fixture. A low light can
// reflect even when it has left the screen. The width in world units
// expands with distance, surface roughness and the pixel footprint.
float deckLobe(vec3 pos,vec2 axis,vec2 vert,vec3 site,float radius,float rough) {
    vec3 to=site-pos;
    float ahead=dot(axis,to.xz);
    float side=dot(vec2(-axis.y,axis.x),to.xz);
    float dist2=max(1.,dot(to,to));
    float slope=dot(vert,vec2(to.y,-ahead));
    float u=side/(.54*radius+rough*sqrt(dist2));
    float v=slope*inversesqrt(dist2);
    float a=1.0/(1.0+u*u+10.*v*v);
    return a*(.088+.912*a)*smoothstep(1.,20.,ahead)*smoothstep(-1.,7.,to.y);
}

vec3 deckDistant(vec3 p,vec3 r,float rough) {
    // Distant light from the same frame. A foreground or a clipped
    // image contributes nothing. The analytic lobes remain available.
    if (!hasSkyline) return vec3(0);
    vec3 q=(p+r*920.0)*deckToWorld;
    if (q.z>=-.001) return vec3(0);
    vec2 st=.5-.5*deckFocal*q.xy/q.z;
    vec2 border=min(st,1.-st);
    float edge=smoothstep(.01,.15,min(border.x,border.y));
    if (edge<=0.) return vec3(0);
    vec4 s=textureLod(surface,st,0.);
    if (s.w<length(p)*1.1 || dot(s.xyz,s.xyz)>2.25) return vec3(0);
    vec4 e=textureLod(farColour,st,clamp(1.+rough*65.,1.,3.5));
    vec3 env=e.rgb/max(.60,e.a);
    return min(env,vec3(2.0))*edge;
}

vec3 deckFinish(vec3 light,vec4 g,vec3 material) {
    if (g.y<1.64 || g.w>850.) return light;
    vec3 N=normalize(g.xyz);
    vec3 P=deckToWorld*vec3((uv*2.-1.)/deckFocal,-1.)*g.w;
    vec3 pos=deckEye+P, V=normalize(-P);
    float nv=clamp(dot(N,V),0.,1.);
    float plane=smoothstep(.85,.99,N.y)*(1.-smoothstep(.77,.96,nv));
    float eligible=plane*(1.-smoothstep(410.,850.,g.w));
    // Leave hot lights and the authored hazard markings on the deck.
    float peak=max(material.r,max(material.g,material.b));
    float stripe=max(material.r-material.g,material.b-max(material.r,material.g));
    eligible*=(1.-smoothstep(.55,.88,peak))*(1.-smoothstep(.065,.13,stripe));
    eligible*=smoothstep(.037,.138,dot(material,Y));
    if (eligible<=.001) return light;

    vec3 R=reflect(-V,N);
    float flatLen=max(.001,length(R.xz));
    vec2 axis=R.xz/flatLen;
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
    vec2 vertical=vec2(flatLen,R.y);
    float rough=.0037+.006*patchiness+.005*grain;
    float coat=smoothstep(.075,.28,dot(material,Y));
    float wet=eligible*(.08+.92*coat)*(.52+.48*patchiness);
    vec3 c=vec3(0);
    // Colored accents use the measured positions of the force-field
    // posts, overhead display lights and flame bowls. They are area
    // light approximations and do not cast auxiliary gameplay lights.
    for (int i=0;i<4;++i) {
        vec2 side=vec2(i<2 ? 1.:-1.,(i%2)==0 ? 1.:-1.);
        vec3 high=vec3(side.x*120.,85.,side.y*350.);
        vec3 low=vec3(side.x*350.,18.,side.y*120.);
        vec3 corner=vec3(side.x*100.,76.,side.y*180.);
        vec3 pylon=vec3(side.x*171.,165.,side.y*290.);
        float rail=deckLobe(pos,axis,vertical,high,1.6,rough)
                  +deckLobe(pos,axis,vertical,low,1.6,rough)
                  +deckLobe(pos,axis,vertical,corner,1.9,rough);
        c+=vec3(.12,.84,1.27)*rail;
        c+=(side.x>0. ? vec3(1.00,.12,.58) : vec3(.40,.47,1.06))*
            deckLobe(pos,axis,vertical,pylon,2.6,rough);
        vec3 board=vec3(side.x*53.-4.,162.,side.y*51.+45.);
        c+=(side.x>0. ? vec3(.28,.61,1.06):vec3(1.3,.54,.09))*
            deckLobe(pos,axis,vertical,board,1.9,rough);
    }
    float fire=deckLobe(pos,axis,vertical,vec3(-283.,92.,283.),6.,rough)
              +deckLobe(pos,axis,vertical,vec3(-253.,92.,598.),7.,rough)
              +deckLobe(pos,axis,vertical,vec3(-597.,92.,251.),6.,rough);
    c+=vec3(2.2,1.,.26)*fire;
    c+=.35*deckDistant(P,R,rough);
    // Carry the original material's fine tooling through the highlights.
    float relief=clamp((luma(light)-luma(material*material))*8.,-.37,.65);
    float broken=(.19+2.07*grain*grain)*(.94+relief);
    float incidence=.35+.65*(1.-nv)*(1.-nv);
    float weight=wet*deckStrength;
    vec3 body=light*(1.0-.53*min(1.,weight));
    vec3 spec=c*incidence*broken*weight*1.32;
    float top=max(spec.x,max(spec.y,spec.z));
    return body+mix(spec,vec3(top),.31*smoothstep(.21,1.35,top))/(1.+.33*top);
}
)glsl"
