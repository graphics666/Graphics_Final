#version 430 core
in vec3 worldPos,worldNormal;
in vec2 texcoord;
flat in int material;
in float tint;
layout(binding=5) uniform sampler2D floorMap;
layout(binding=6) uniform sampler2D barkMap;
layout(binding=7) uniform sampler2D alpineMap;
layout(binding=8) uniform samplerCube fireShadow;
layout(binding=3) uniform sampler2D branchMap;
layout(binding=4) uniform sampler2D pitColor;
layout(binding=11) uniform sampler2D pitNormal;
layout(binding=12) uniform sampler2D cliffMap;
layout(binding=13) uniform sampler2D cliffNormal;
layout(binding=14) uniform sampler2D floorNormal;
uniform vec3 eye,moonDirection;
uniform float clockTime;
out vec4 color;
const vec3 firePos=vec3(0,1.18,0);
float flicker(float t) {return .96+.065*sin(8.1*t)+.045*sin(12.7*t+1.3)+.028*sin(21.1*t);}
float shadowAt(vec3 p,vec3 n) {
    vec3 dir=p+n*.025-firePos;
    float major=max(abs(dir.x),max(abs(dir.y),abs(dir.z)));
    float ref=(18.-18.*.09/max(major,.09))/(18.-.09);
    float bias=.0012+.0013*(1.-abs(dot(n,normalize(dir))));
    float scale=.017*major;
    float s=0.;
    for(int i=0;i<6;i++) {
        float a=float(i)*2.39996;
        vec3 offset=vec3(cos(a),sin(a),sin(a*1.7))*scale;
        s+=step(ref-bias,texture(fireShadow,dir+offset).r);
    }
    return s/6.;
}
float triRock(vec3 p,vec3 n){
    vec3 w=pow(abs(n),vec3(3)); w/=max(.001,w.x+w.y+w.z);
    return dot(w,vec3(texture(alpineMap,p.yz).g,texture(alpineMap,p.xz).g,texture(alpineMap,p.xy).g));
}
vec3 perturb(vec3 n,vec2 uv,vec3 detail,float strength) {
    vec3 p1=dFdx(worldPos),p2=dFdy(worldPos);
    vec2 u1=dFdx(uv),u2=dFdy(uv);
    vec3 a=cross(p2,n),b=cross(n,p1);
    vec3 tangent=a*u1.x+b*u2.x,bitangent=a*u1.y+b*u2.y;
    float inv=inversesqrt(max(1.e-12,max(dot(tangent,tangent),dot(bitangent,bitangent))));
    return normalize(n+strength*inv*(tangent*detail.x+bitangent*detail.y));
}
void main() {
    vec3 p=worldPos,n=normalize(worldNormal);
    float radius=length(p.xz),dist=length(p-eye);
    vec3 base=vec3(.15),emission=vec3(0);
    float grassLight=0.,spec=.03;
    if(material==0) {
        vec3 floorColor=texture(floorMap,p.xz*.43).rgb;
        vec3 meadow=texture(alpineMap,p.xz*.24+vec2(.31,.66)).rgb;
        float earth=mix(.25,.9,1.-smoothstep(1.3,4.2,radius));
        base=mix(meadow*vec3(.96,1.05,.83),floorColor,earth);
        base*=mix(.16,.77,smoothstep(.86,1.65,radius));
        if(radius<42.)n=perturb(n,p.xz*.43,2.*texture(floorNormal,p.xz*.43).rgb-1.,1.1);
        if(radius>42.) {
            vec3 weights=pow(abs(n),vec3(2.5));weights/=max(.001,dot(weights,vec3(1)));
            vec3 q=p*.108;
            vec3 rock=texture(cliffMap,q.yz).rgb*weights.x+texture(cliffMap,q.xz).rgb*weights.y+texture(cliffMap,q.xy).rgb*weights.z;
            vec3 slope=texture(cliffNormal,q.yz).zxy*weights.x+texture(cliffNormal,q.xz).xzy*weights.y+texture(cliffNormal,q.xy).xyz*weights.z;
            float strata=texture(cliffMap,p.xz*.052+vec2(.1,.4)).g;
            n=normalize(n+.95*(slope-weights*.5-.5));
            float snow=smoothstep(11.,22.,p.y+3.8*sin(p.x*.17+p.z*.09)+10.*strata)
                *smoothstep(.40,.88,n.y+.46*strata);
            base=mix(vec3(.046,.057,.069)+rock*.82,vec3(.62,.73,.88)*(.81+.53*strata),snow);
        }
    } else if(material==1 || material==8) {
        vec3 living=mix(vec3(.068,.125,.033),vec3(.27,.31,.069),tint);
        base=material==8?vec3(.46,.34,.14):mix(living,vec3(.30,.26,.095),smoothstep(.67,.99,tint));
        base*=.48+.62*texcoord.y;grassLight=.33;
    } else if(material==2) {
        vec4 twig=texture(branchMap,texcoord);
        if(twig.a<.23)discard;
        base=vec3(.028,.054,.045)+twig.rgb*(.72+.5*tint);
        grassLight=.08;
    } else if(material==3 || material==5) {
        vec3 bark=texture(barkMap,vec2(texcoord.x*2.2+tint,texcoord.y*.92)).rgb;
        base=bark*(material==5?.53:.84);
        if(material==5) {
            float heat=(1.-smoothstep(.18,.84,radius))*smoothstep(.09,.50,p.y);
            float cracks=1.-smoothstep(.052,.14,bark.r);
            emission=vec3(1.9,.16,.009)*heat*cracks;
        }
    } else if(material==6) {
        float r=length(texcoord-.5), rings=.5+.5*sin(96.*r+1.2*sin(texcoord.y*19.));
        base=mix(vec3(.115,.066,.035),vec3(.30,.17,.073),rings)*(.46+.54*smoothstep(.24,.46,r));
    } else if(material==4) {
        float detail=triRock(p*2.4+vec3(tint*5.),n);
        base=mix(vec3(.067,.076,.081),vec3(.24,.245,.23),clamp(detail*1.65+tint*.27,0.,1.));
        spec=.09;
    } else if(material==9) {
        base=texture(pitColor,texcoord).rgb;
        n=perturb(n,texcoord,texture(pitNormal,texcoord).rgb*2.-1.,1.2);
        spec=.044;
    } else {
        float fissure=texture(barkMap,p.xz*2.4+p.y).r;
        base=vec3(.033,.023,.018);
        emission=vec3(2.4,.16,.005)*smoothstep(.06,.31,fissure)*(.3+tint)*flicker(clockTime+tint);
    }
    vec3 delta=firePos-p, l=normalize(delta),v=normalize(eye-p);
    float d2=dot(delta,delta);
    float fireDiffuse=max(dot(n,l),0.)+grassLight*max(dot(-n,l),0.);
    float visibility=d2<150.?shadowAt(p,n):1.;
    vec3 fire=vec3(8.9,3.55,1.18)*flicker(clockTime)/(1.+d2);
    vec3 fill=vec3(.025,.049,.091)*(.65+.45*max(n.y,0.));
    if(material==0)fill+=vec3(.035,.055,.075)*smoothstep(12.,27.,p.y)*max(n.y,0.);
    vec3 moon=vec3(.20,.32,.51)*max(dot(n,moonDirection),0.);
    vec3 radiance=base*(fill+moon+fire*(.13+visibility*(.16+.93*fireDiffuse)));
    radiance+=spec*fire*visibility*pow(max(dot(n,normalize(v+l)),0.),24.)+emission;
    float haze=1.-exp(-dist*.0038);
    radiance=mix(radiance,vec3(.029,.059,.108),haze);
    color=vec4(radiance,1);
}
