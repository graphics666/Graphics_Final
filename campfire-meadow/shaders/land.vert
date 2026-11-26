#version 430 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec2 kindTint;
uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform vec2 projection; // cot(fov/2)/aspect, cot(fov/2)
uniform vec2 clipRange;
uniform float clockTime;
out vec3 worldPos,worldNormal;
out vec2 texcoord;
flat out int material;
out float tint;
void main() {
    material=int(kindTint.x+.5); tint=kindTint.y;
    vec3 p=position;
    if(material==1 || material==8) {
        float sway=sin(.9*p.z+.63*p.x+clockTime*1.25)+.4*sin(p.x*2.7-clockTime*1.9);
        p.xz+=vec2(.023,.011)*sway*uv.y*uv.y;
    }
    worldPos=p;worldNormal=normal;texcoord=uv;
    vec3 v=p-eye;
    float z=dot(v,frontAxis), near=clipRange.x, far=clipRange.y;
    gl_Position=vec4(dot(v,rightAxis)*projection.x,dot(v,upAxis)*projection.y,
                     ((far+near)*z-2.*far*near)/(far-near),z);
}
