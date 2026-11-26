#version 430 core
layout(binding=0) uniform sampler3D noiseAtlas;
layout(binding=1) uniform sampler3D densityField;
layout(binding=2) uniform sampler3D lightField;
uniform vec3 rightAxis,upAxis,frontAxis,eye,moonDirection;
uniform vec2 resolution,projection;
uniform float clockTime;
out vec4 color;
float hash(vec2 p) {
    vec3 q=fract(p.xyx*.1031);q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float stars(vec3 rd,float frequency,float threshold) {
    vec2 coord=vec2(atan(rd.x,rd.z),asin(rd.y))*frequency;
    vec2 cell=floor(coord),d=fract(coord)-(.19+.62*vec2(hash(cell+.14),hash(cell+.72)));
    return step(threshold,hash(cell))*exp(-dot(d,d)*37.)*(.14+1.75*pow(hash(cell+.3),5.));
}
void main() {
    vec2 screen=(gl_FragCoord.xy/resolution*2.-1.)/projection;
    vec3 rd=normalize(frontAxis+rightAxis*screen.x+upAxis*screen.y);
    float h=max(rd.y,0.),angle=length(rd-moonDirection);
    vec3 bg=mix(vec3(.037,.064,.112),vec3(.003,.009,.026),smoothstep(-.04,.58,h));
    bg+=vec3(.60,.75,1.)*(stars(rd,270.,.991)+stars(rd,460.,.981)*.50)*smoothstep(.00,.23,h);
    bg+=vec3(.15,.23,.38)*(exp(-angle*12.)+exp(-angle*52.));
    vec3 east=normalize(cross(vec3(0,1,0),moonDirection));
    vec2 lunar=vec2(dot(rd,east),dot(rd,cross(moonDirection,east)))/.026;
    float r=dot(lunar,lunar);
    if(r<1. && dot(rd,moonDirection)>0.) {
        vec3 normal=vec3(lunar,sqrt(1.-r));
        float maria=texture(noiseAtlas,normal*.32+.23).g*.7+texture(noiseAtlas,normal*.98+.41).g*.3;
        vec3 disc=vec3(1.65,1.83,2.03)*(.5+.60*smoothstep(.26,.65,maria))*(.65+.35*normal.z);
        bg=mix(bg,disc,smoothstep(0.,.065,1.-r));
    }
    // Sky distances are hundreds of times larger than a step across the clearing.
    vec3 ro=vec3(0.,2.,-8.)+eye*.002;
    vec3 travel=normalize(vec3(rd.x*1.68+.56*rd.z,rd.y*1.47-.05*rd.z,rd.z));
    vec3 inv=mix(vec3(-1),vec3(1),greaterThanEqual(travel,vec3(0)))/max(abs(travel),vec3(1.e-5));
    vec3 u=(vec3(-29,-4,-8)-ro)*inv,v=(vec3(29,21,54)-ro)*inv;
    vec3 lo=min(u,v),hi=max(u,v);
    float near=max(0.,max(lo.x,max(lo.y,lo.z))),far=min(hi.x,min(hi.y,hi.z));
    float trans=1.;vec3 sum=vec3(0);
    if(far>near) {
        float dt=(far-near)/152., t=near+dt*(.38+.24*hash(gl_FragCoord.xy));
        float mu=dot(moonDirection,rd);
        for(int i=0;i<152;i++,t+=dt) {
            vec3 p=ro+travel*t;
            vec3 uv=(p-vec3(-29,-4,-8))/vec3(58,25,62);
            // Altitude-dependent advection maintains alignment of mass and shadow.
            uv.x+=.012*sin(.021*clockTime+.17*p.y)+.006*sin(.031*clockTime+.11*p.z);
            float d=texture(densityField,uv).r;
            if(d<.004)continue;
            vec2 shadow=texture(lightField,uv).rg;
            float tau=3.2*shadow.r;
            float phase=.37+.14*.62/pow(max(.05,1.40-1.26*mu),1.5);
            vec3 source=vec3(.023,.038,.065)*(.25+.8*shadow.g)
                       +vec3(.27,.40,.60)*(phase*exp(-tau)+.085*exp(-tau*.23));
            float absorb=1.-exp(-d*dt*2.8);
            sum+=trans*absorb*source;trans*=1.-absorb;
            if(trans<.008)break;
        }
    }
    color=vec4(sum+trans*bg,1.);
}
