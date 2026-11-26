#version 430 core
layout(binding=0) uniform sampler3D atlas;
layout(binding=9) uniform sampler2D scenery;
layout(binding=10) uniform sampler2D sceneDepth;
uniform vec2 resolution,projection,clipRange;
uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform float clockTime;
out vec4 color;
float noise(vec3 p){return textureLod(atlas,p,0.).g-.5;}
float hash(vec2 p){return fract(52.9829189*fract(dot(p,vec2(.06711056,.00583715))));}
float tongue(vec3 p,vec2 root,float height,float width,float seed) {
    height*=.89+.13*sin(2.3*clockTime+seed)+.09*sin(3.8*clockTime+seed*2.);
    float h=clamp((p.y-.12)/height,0.,1.);
    vec2 bend=vec2(.20*sin(7.4*h+seed+clockTime*1.8)+.18*h,
                   .14*sin(7.*h-seed+clockTime*1.2))*h;
    vec2 d=p.xz-root*(1.-h*.37)-bend;
    float twist=seed+h*3.2;
    d=mat2(cos(twist),sin(twist),-sin(twist),cos(twist))*d;
    d.y*=1.85;
    float radius=width*pow(max(1.-h,0.),.66)*(.70+.42*sin(3.14*h));
    return (radius-length(d))*smoothstep(.05,.24,p.y)-max(0.,p.y-height-.12);
}
void main() {
    vec2 uv=gl_FragCoord.xy/resolution;
    vec3 back=texture(scenery,uv).rgb;
    vec2 screen=(uv*2.-1.)/projection;
    vec3 rd=normalize(frontAxis+screen.x*rightAxis+screen.y*upAxis);
    float depth=texture(sceneDepth,uv).r;
    float opaque=clipRange.x*clipRange.y/(clipRange.y-depth*(clipRange.y-clipRange.x))/dot(rd,frontAxis);
    vec3 inv=mix(vec3(-1),vec3(1),greaterThanEqual(rd,vec3(0)))/max(abs(rd),vec3(.00001));
    vec3 a=(vec3(-1.65,.10,-1.65)-eye)*inv,b=(vec3(3.7,6.7,2.2)-eye)*inv;
    vec3 entry=min(a,b),exitPt=max(a,b);
    float start=max(0.,max(entry.x,max(entry.y,entry.z))),end=min(opaque,min(exitPt.x,min(exitPt.y,exitPt.z)));
    if(end<=start){color=vec4(back,1);return;}
    float dt=min(.032,(end-start)/87.);
    float t=start+dt*(.22+.56*hash(gl_FragCoord.xy));
    float trans=1.;vec3 radiance=vec3(0);
    for(int i=0;i<340 && t<end;i++,t+=dt) {
        vec3 p=eye+rd*t;
        vec3 flow=p-vec3(.08,1.25,.055)*clockTime;
        float large=noise(flow*.34+.37),medium=noise(flow*.78+large*.21+.18),detail=noise(flow*1.63+.51);
        float y=p.y;
        float mass=0.,heat=0.;
        if(y<2.95 && length(p.xz)<1.55) {
            vec3 q=p;
            vec3 rising=flow*vec3(.71,.23,.68);
            float swirl=noise(rising+.24);
            rising.xz+=vec2(large,medium)*.14;
            float filament=noise(rising*2.2+.72)+.42*noise(rising*4.7+.41);
            q.xz-=vec2(swirl,noise(rising+.70))*(.31+.20*y);
            q.xz-=vec2(filament,noise(rising*2.13+.37))*.135;
            float s=tongue(q,vec2(-.29,-.17),2.21,.36,.7);
            s=max(s,tongue(q,vec2(.18,.10),2.67,.39,3.2));
            s=max(s,tongue(q,vec2(.40,-.19),1.54,.26,5.1));
            s=max(s,tongue(q,vec2(-.46,.19),1.45,.29,1.7));
            s=max(s,tongue(q,vec2(.01,-.43),1.53,.25,2.1));
            float turbulence=.10*large+.115*swirl+.095*filament+.035*detail;
            float sheet=s+turbulence;
            float rind=1.-smoothstep(.048,.18,sheet);
            float breaks=mix(.14,1.,smoothstep(-.20,.08,filament+.19*(1.-y/2.7)));
            mass=smoothstep(-.024,.050,sheet)*(.40+.60*rind)*breaks*smoothstep(.1,.3,y);
            heat=clamp(.15+1.6*sheet+.32*(1.-y/2.7)+.44*filament+.08*detail,0.,1.);
        }
        vec2 center=vec2(.085*y*y+.06*sin(1.7*y-clockTime*.8),.05*y);
        float smokeHeight=smoothstep(.7,1.9,y)*(1.-smoothstep(3.3,6.6,y));
        float smokeRadius=.25+.15*y;
        float radial=length(p.xz-center)/smokeRadius;
        float soot=smoothstep(-.16,.65,1.-radial+large*1.4+medium*.80+detail*.31)*smokeHeight*(1.-mass*.85);
        float sigma=mass*3.2+soot*1.60;
        if(sigma>.001) {
            float absorb=1.-exp(-sigma*dt);
            vec3 flame=mix(vec3(1.08,.016,.001),vec3(4.2,.55,.005),smoothstep(.12,.51,heat));
            flame=mix(flame,vec3(7.3,2.5,.23),smoothstep(.46,.78,heat));
            flame=mix(flame,vec3(9.,5.3,1.4),smoothstep(.75,.95,heat));
            vec3 smoke=vec3(.035,.046,.067)*(.52+.85*large)+vec3(.89,.29,.082)*exp(-1.30*max(0.,y-.85))*(.53+1.0*medium);
            vec3 source=(mass*3.2*flame+soot*1.60*smoke)/sigma;
            radiance+=trans*source*absorb;trans*=1.-absorb;
            if(trans<.008)break;
        }
    }
    color=vec4(radiance+trans*back,1.);
}
