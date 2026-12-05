#version 430 core
layout(location=0) in vec3 position;
layout(location=1) in vec3 normal;
layout(location=2) in vec2 uv;
layout(location=3) in vec2 kindTint;
layout(location=4) in float treeID;
layout(std430, binding=1) readonly buffer TreeAnchors { vec4 trees[]; };
uniform vec3 eye,rightAxis,upAxis,frontAxis;
uniform vec2 projection;
uniform vec2 clipRange;
uniform float clockTime;
uniform float windStrength;
uniform float orthoExtent;
uniform float reflectionPlane;
out vec3 worldPos,worldNormal;
out vec2 texcoord;
flat out int material;
out float tint;
void main() {
    material = int(kindTint.x + .5);
    tint = kindTint.y;
    vec3 p = position;
    vec3 n = normal;
    if (treeID > .5) {
        vec4 trunk = trees[int(treeID)];
        float h = clamp((position.y - trunk.y) / trunk.w, 0.0, 1.0);
        float weather = clamp((windStrength - 1.0) / 4.5, 0.0, 1.0);
        float phase = dot(trunk.xz, vec2(.08, .05));
        float bend = sin(clockTime * 1.58 - phase)
                   + .26 * sin(clockTime * 3.8 + 2.7 * phase);
        vec2 downwind = vec2(.89, .46);
        vec2 crosswind = vec2(-.46, .89);
        float stemFlex = material == 25 || material == 26 ? 1.65 : 1.0;
        vec2 tilt = downwind * ((.009 + .052 * weather) * bend + .017 * weather) * stemFlex
                  + crosswind * .021 * weather * sin(clockTime * 1.7 - phase * 1.4);
        p.xz += tilt * trunk.w * h * h;
        n.y -= dot(n.xz, tilt) * 2.0 * h;
        if (material >= 19 && material <= 24) {
            vec2 radial = (position.xz - trunk.xz) / trunk.w;
            float reach = length(radial);
            float flex = smoothstep(.016, .18, reach);
            float branchPhase = phase + 5.0 * h + dot(radial, vec2(8.5, -5.4));
            float gust = sin(clockTime * 2.28 - branchPhase)
                       + .25 * sin(clockTime * 4.04 + branchPhase * 1.3);
            float bend = (.007 + .034 * weather) * gust * flex;
            p.xz += trunk.w * bend * (downwind + .25 * crosswind);
            p.y += trunk.w * bend * dot(downwind, radial / max(reach, .02)) * .73;
            n.y -= bend * dot(downwind, n.xz) * 2.2;
            if (material == 21)
                p += n * (.003 + .005 * weather) * flex * sin(clockTime * 7.8 + dot(position, vec3(7.0, 5.0, 8.0)));
        }
        if (material == 26)
            p += n * (.002 + .003 * weather) * uv.y * sin(clockTime * 7.2 + phase + 12.0 * tint);
        n = normalize(n);
    }
    if (material == 1 || material == 8) {
        float gust = sin(.45 * p.z + .32 * p.x + clockTime * 1.15)
                   + .45 * sin(1.35 * p.x - .85 * p.z + clockTime * 2.05)
                   + .22 * sin(2.9 * p.z + clockTime * 3.1 + tint * 6.28);
        float bend = uv.y * uv.y;
        p.xz += vec2(.020, .009) * (gust + (windStrength - 1.0) * .25) * bend * windStrength;
        p.y  -= .006 * abs(gust) * bend * windStrength;
    } else if ((material >= 15 && material <= 17) || material == 27) {
        // The stalk, bracts and composite flower head follow the same gust.
        // Pigment variation must not move individual florets away from the disk.
        float h = clamp(uv.y, 0.0, 1.0);
        float gust = sin(.45 * p.z + .32 * p.x + clockTime * 1.15)
                   + .41 * sin(1.35 * p.x - .85 * p.z + clockTime * 2.05);
        float bend = h * h * windStrength;
        p.xz += vec2(.012, .0055) * (gust + (windStrength - 1.0) * .23) * bend;
        p.y  -= .0032 * abs(gust) * bend;
    } else if (material == 2 || material == 14) {
        float breeze = sin(.52 * p.x + .31 * p.z + clockTime * 1.65);
        p.xz += vec2(.014, .008) * breeze * (material == 14 ? .46 : uv.y) * windStrength;
    }
    worldPos = p;
    worldNormal = n;
    texcoord = uv;
    gl_ClipDistance[0] = p.y - reflectionPlane;
    vec3 v = p - eye;
    float z = dot(v, frontAxis), near = clipRange.x, far = clipRange.y;
    if (orthoExtent > 0.0) {
        gl_Position = vec4(dot(v, rightAxis) / orthoExtent, dot(v, upAxis) / orthoExtent,
                           (2.0 * z - far - near) / (far - near), 1.0);
    } else {
        gl_Position = vec4(dot(v, rightAxis) * projection.x, dot(v, upAxis) * projection.y,
                           ((far + near) * z - 2. * far * near) / (far - near), z);
    }
}
