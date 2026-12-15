#version 430 core
layout(binding=15) uniform sampler2D fireLights;
uniform vec3 eye, rightAxis, upAxis, frontAxis, skyTint;
uniform vec2 projection, clipRange, resolution;
uniform float clockTime, drift, snowfall;
out vec2 flakeUV;
flat out vec4 light;

const vec2 corners[6] = vec2[6](vec2(-1,-1),vec2(1,-1),vec2(1,1),
                                vec2(-1,-1),vec2(1,1),vec2(-1,1));
vec3 random3(float id) {
    vec3 p = fract(id * vec3(.1031,.0973,.1099));
    p += dot(p,p.yzx + 19.19);
    return fract((p.xxy + p.yzz) * p.zyx);
}

void main() {
    float id = float(gl_InstanceID + 1);
    vec3 seed = random3(id), shape = random3(id + 203.17);
    float phase = shape.y * 6.283 + clockTime * (1.3 + shape.x);
    vec3 span = vec3(24.0, 14.0, 24.0);
    // Wrap in world space, fading at the edges of the moving volume.
    vec3 fall = vec3(drift * .34 + .27 * sin(phase), -clockTime * (.54 + .86 * shape.x),
                     drift * .16 + .19 * cos(phase * 1.31));
    vec3 delta = mod(span * (seed + .5) + fall - eye, span) - .5 * span;
    float z = dot(delta, frontAxis), dist = length(delta);
    if (z < .18 || dist > 12.0 || shape.z > snowfall) {
        gl_Position = vec4(2., 2., 2., 1.);
        return;
    }
    float pixel = 2.0 * z / (resolution.y * projection.y);
    float radius = .0031 + .0094 * shape.x * shape.x;
    float size = max(radius, 1.2 * pixel);
    flakeUV = corners[gl_VertexID];
    vec2 offset = flakeUV * vec2(size, size * (1.1 + .32 * sin(phase)));
    offset.x -= .38 * offset.y;
    vec2 p = vec2(dot(delta, rightAxis), dot(delta, upAxis)) + offset;
    float n = clipRange.x, f = clipRange.y;
    gl_Position = vec4(p * projection, ((f+n)*z - 2.*f*n)/(f-n), z);
    float fade = smoothstep(.35,1.6,dist) * (1.0-smoothstep(8.,12.,dist))
               * (1.0-smoothstep(5.,7.,abs(delta.y)));
    vec3 toFire = eye + delta - vec3(0,1.15,0);
    vec3 fire = texelFetch(fireLights, ivec2(4,1),0).rgb / (1.0 + dot(toFire,toFire));
    light = vec4(skyTint * vec3(1.51,1.69,1.93) + .56 * fire,
                 fade * radius / size * (.78 + .21 * sin(phase)) * smoothstep(0.,.12,snowfall-shape.z));
}
