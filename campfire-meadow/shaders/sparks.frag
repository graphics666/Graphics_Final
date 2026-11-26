#version 430 core
layout(binding=10) uniform sampler2D sceneDepth;
uniform vec2 resolution;
in float life,brightness;
out vec4 color;
void main(){
    if(gl_FragCoord.z>texture(sceneDepth,gl_FragCoord.xy/resolution).r)discard;
    vec2 d=2.*gl_PointCoord-1.;
    float glow=exp(-3.*dot(d,d))*life*brightness;
    color=vec4(vec3(3.5,.77,.09)*glow,1);
}
