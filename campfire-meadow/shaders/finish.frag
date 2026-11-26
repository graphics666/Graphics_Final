#version 430 core
layout(binding=9) uniform sampler2D frame;
uniform vec2 resolution;
out vec4 color;
float luma(vec3 c){return dot(c,vec3(.299,.587,.114));}
vec3 antialias(vec2 uv) {
    vec2 px=1./resolution;
    vec3 center=textureLod(frame,uv,0.).rgb;
    float nw=luma(textureLod(frame,uv+px*vec2(-1,1),0.).rgb);
    float ne=luma(textureLod(frame,uv+px,0.).rgb);
    float sw=luma(textureLod(frame,uv-px,0.).rgb);
    float se=luma(textureLod(frame,uv+px*vec2(1,-1),0.).rgb);
    float low=min(luma(center),min(min(nw,ne),min(sw,se)));
    float high=max(luma(center),max(max(nw,ne),max(sw,se)));
    if(high-low<max(.005,high*.09))return center;
    vec2 dir=vec2(-nw-ne+sw+se,nw+sw-ne-se);
    dir=clamp(dir/(min(abs(dir.x),abs(dir.y))+.04*(nw+ne+sw+se)+.002),-4.,4.)*px;
    return .5*(textureLod(frame,uv-dir*.24,0.).rgb+textureLod(frame,uv+dir*.24,0.).rgb);
}
void main(){
    vec2 uv=gl_FragCoord.xy/resolution;
    vec3 c=antialias(uv);
    vec3 halo=.032*textureLod(frame,uv,4.).rgb+.035*textureLod(frame,uv,6.).rgb+.037*textureLod(frame,uv,7.).rgb;
    c=(c+halo)*(.96-.075*dot(uv-.5,uv-.5));
    // Keep amber and red distinct as the high-luminance cores roll into white.
    c=c*(2.51*c+.03)/(c*(2.43*c+.59)+.14);
    color=vec4(pow(clamp(c,0.,1.),vec3(1./2.2)),1);
}
