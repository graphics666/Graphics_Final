#version 430 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec2 kindTint;
uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform vec2 projection;
uniform vec2 clipRange;
uniform float clockTime;
out vec3 worldPos,worldNormal;
out vec2 texcoord;
flat out int material;
out float tint;
void main() {
    material = int(kindTint.x + .5);
    tint = kindTint.y;
    vec3 p = position;
    if (material == 1 || material == 8) {
        float gust = sin(.45 * p.z + .32 * p.x + clockTime * 1.15)
                   + .45 * sin(1.35 * p.x - .85 * p.z + clockTime * 2.05)
                   + .22 * sin(2.9 * p.z + clockTime * 3.1 + tint * 6.28);
        float bend = uv.y * uv.y;
        p.xz += vec2(.020, .009) * gust * bend;
        p.y  -= .006 * abs(gust) * bend;
    } else if (material == 2) {
        float breeze = sin(.28 * p.x + .21 * p.z + clockTime * .85);
        p.xz += vec2(.014, .008) * breeze * uv.y;
    }
    worldPos = p;
    worldNormal = normal;
    texcoord = uv;
    vec3 v = p - eye;
    float z = dot(v, frontAxis), near = clipRange.x, far = clipRange.y;
    gl_Position = vec4(dot(v, rightAxis) * projection.x, dot(v, upAxis) * projection.y,
                       ((far + near) * z - 2. * far * near) / (far - near), z);
}
