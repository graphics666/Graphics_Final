#version 430 core
out vec4 pixel;
layout(binding=0) uniform sampler3D noiseAtlas;
layout(binding=1) uniform sampler3D densityField;
layout(binding=2) uniform sampler3D lightDepth;
layout(binding=3) uniform sampler3D nextDensity;
layout(binding=4) uniform sampler3D nextLight;
uniform vec3 boxMin,boxSize,lightDir;
uniform vec2 resolution,viewAngle;
uniform float weatherBlend,weatherTime,night;
uniform int steps, selfShadow;

float hash(vec2 p) {
    vec3 q=fract(p.xyx*.1031);
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float stars(vec3 rd) {
    vec2 p=vec2(atan(rd.x,rd.z),asin(rd.y))*360.0;
    vec2 cell=floor(p);
    float random=hash(cell);
    vec2 center=.19+.62*vec2(hash(cell+.14),hash(cell+.72));
    vec2 delta=fract(p)-center;
    return step(.985,random)*exp(-dot(delta,delta)*55.)*(.24+pow(hash(cell+.3),5.)*1.5);
}
vec3 sky(vec3 rd) {
    float h=max(rd.y,0.0), angle=length(rd-lightDir);
    vec3 daylight=mix(vec3(.25,.43,.65),vec3(.030,.119,.25),smoothstep(-.05,.66,h));
    daylight+=vec3(.27,.21,.16)*exp(-angle*6.)+vec3(2.6,2.05,1.4)*exp(-angle*52.);
    daylight+=vec3(9,7,4)*(1.-smoothstep(.007,.009,angle));
    vec3 darkness=mix(vec3(.026,.048,.094),vec3(.002,.006,.019),smoothstep(-.12,.65,h));
    darkness+=vec3(.65,.78,1.)*stars(rd)*smoothstep(-.04,.18,h);
    darkness+=vec3(.22,.31,.51)*(exp(-angle*9.)+.8*exp(-angle*48.));
    vec3 east=normalize(cross(vec3(0,1,0),lightDir));
    vec2 disc=vec2(dot(rd,east),dot(rd,cross(lightDir,east)))/.015;
    float r2=dot(disc,disc);
    if(r2<1.0) {
        vec3 normal=vec3(disc,sqrt(1.-r2));
        float terrain=texture(noiseAtlas,normal*.36+.17).g*.7+texture(noiseAtlas,normal*1.1).g*.3;
        float albedo=.68+.75*smoothstep(.30,.63,terrain);
        float phase=.42+.58*max(dot(normal,normalize(vec3(-.4,.27,1))),0.);
        darkness=mix(darkness,vec3(1.15,1.32,1.53)*phase*albedo,smoothstep(0.,.09,1.-r2));
    }
    return mix(daylight,darkness,night);
}
float hg(float g,float mu) {
    return (1.-g*g)/pow(max(.01,1.+g*g-2.*g*mu),1.5);
}
// Resolve small gaps below the cached volume's voxel size at the optical surface.
float edgeDensity(float coarse,vec3 position) {
    vec3 p=position-vec3(.055,.023,.019)*weatherTime;
    vec2 medium=textureLod(noiseAtlas,p*.27+.62,0.).rg;
    vec2 small=textureLod(noiseAtlas,p*.77+.21,0.).rg;
    float erosion=.26*medium.r+.11*small.r+.18*(medium.g-.5)+.095*(small.g-.5);
    return max(coarse*.25,coarse-erosion*(1.-smoothstep(.15,.97,coarse)))*1.24;
}
void main() {
    vec2 screen=(2.*gl_FragCoord.xy-resolution)/resolution.y;
    float yaw=viewAngle.x,pitch=viewAngle.y;
    vec3 front=vec3(sin(yaw)*cos(pitch),sin(pitch),cos(yaw)*cos(pitch));
    vec3 right=vec3(cos(yaw),0,-sin(yaw));
    vec3 rd=normalize(front+.46*(screen.x*right+screen.y*cross(front,right)));
    vec3 ro=vec3(0,2,-8);
    vec3 background=sky(rd);
    vec3 inv=mix(vec3(-1),vec3(1),greaterThanEqual(rd,vec3(0)))/max(abs(rd),vec3(.00001));
    vec3 a=(boxMin-ro)*inv,b=(boxMin+boxSize-ro)*inv;
    vec3 begin=min(a,b), end=max(a,b);
    float t0=max(0.,max(begin.x,max(begin.y,begin.z)));
    float t1=min(end.x,min(end.y,end.z));
    vec3 radiance=vec3(0);
    float trans=1.;
    if(t1>t0) {
        float dt=(t1-t0)/float(steps);
        float t=t0+dt*(.22+.56*hash(gl_FragCoord.xy));
        float mu=dot(rd,lightDir);
        float phase=.42+.10*hg(.64,mu);
        vec3 beam=mix(vec3(2.12,1.85,1.48),vec3(.52,.65,.87),night);
        vec3 ambient=mix(vec3(.135,.17,.21),vec3(.027,.040,.062),night);
        vec3 mist=mix(vec3(.51,.64,.81),vec3(.036,.060,.105),night);
        for(int i=0;i<steps;i++,t+=dt) {
            vec3 position=ro+rd*t;
            vec3 uv=(position-boxMin)/boxSize;
            float d=mix(texture(densityField,uv).r,texture(nextDensity,uv).r,weatherBlend);
            vec2 optical=mix(texture(lightDepth,uv).rg,texture(nextLight,uv).rg,weatherBlend);
            if(d>.001) d=edgeDensity(d,position);
            float tau=optical.x*3.4*float(selfShadow);
            float direct=exp(-tau), scattered=exp(-.23*tau);
            float ambientAccess=.16+.80*optical.y;
            vec3 source=ambient*ambientAccess+beam*(phase*direct+.083*scattered+.021*exp(-.085*tau));
            // Distant banks lose contrast through the air between them and the camera.
            source=mix(source,mist,1.-exp(-max(t-15.,0.)*.009));
            float cloudExt=d*3.4;
            float airExt=mix(.038,.009,night)*exp(-max(ro.y+rd.y*t,0.)*.115);
            float humidity=.36+.64*smoothstep(5.,23.,t);
            airExt*=humidity;
            vec3 air=mist*.15+beam*direct*(.038+.026*hg(.82,mu));
            float ext=cloudExt+airExt;
            float absorb=1.-exp(-dt*ext);
            radiance+=trans*absorb*(cloudExt*source+airExt*air)/max(ext,.00001);
            trans*=1.-absorb;
            if(trans<.003) break;
        }
    }
    vec3 linear=radiance+trans*background;
    linear*=mix(.89,.68,night);
    // Filmic toe and shoulder preserve deep shadows and compress the solar aureole.
    vec3 mapped=(linear*(2.51*linear+.03))/(linear*(2.43*linear+.59)+.14);
    pixel=vec4(pow(clamp(mapped,0.,1.),vec3(1./2.2)),1.);
}
