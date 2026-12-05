#version 430 core
layout(binding = 4) uniform sampler2DArray skyLighting;
layout(binding = 7) uniform sampler2D rainImpacts;
layout(binding = 15) uniform sampler2D fireLights;
uniform vec3 eye, rightAxis, upAxis, frontAxis, stormTint;
uniform vec2 projection, clipRange, resolution;
uniform bool prefilteredSky;
out vec2 dropUV;
flat out vec3 dropLight;
flat out float coverage;

void main() {
    const vec2 corners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1),
                                    vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    ivec2 size = textureSize(rainImpacts, 0);
    ivec2 cell = ivec2(gl_InstanceID % size.x, gl_InstanceID / size.x);
    vec4 impact = texelFetch(rainImpacts, cell, 0);
    float type = floor(impact.w);
    float age = 2.0 * fract(impact.w);
    float drop = float(gl_VertexID / 6);
    float seed = fract(dot(impact.xz, vec2(41.27, 38.56)));
    float upward = mix(.22, .48, min(type, 1.0)) + .18 * seed + .10 * drop;
    float ageLimit = 2.0 * upward / 9.81;
    // The top of a splash lasts only a fraction of the ripple's lifetime.
    if (impact.w < 0.0 || age >= ageLimit || (type == 0.0 && drop > 0.0)) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float angle = 6.2831853 * seed + drop * 2.4;
    vec2 lateralSpeed = vec2(cos(angle), sin(angle)) * mix(.25, .83, seed);
    if (type == 2.0) lateralSpeed *= .68;
    vec3 velocity = vec3(lateralSpeed.x, upward - 9.81 * age, lateralSpeed.y);
    vec3 center = impact.xyz + vec3(lateralSpeed.x * age, age * (upward - 4.905 * age) + .003,
                                    lateralSpeed.y * age);
    vec3 toDrop = center - eye;
    float range = length(toDrop);
    float viewDepth = dot(toDrop, frontAxis);
    if (range > 10.0 || viewDepth <= clipRange.x) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    vec3 ray = toDrop / max(range, .01);
    vec3 motion = velocity - ray * dot(ray, velocity);
    float motionSpeed = length(motion);
    vec3 axis = motionSpeed > .001 ? motion / motionSpeed : normalize(cross(ray, rightAxis));
    vec3 lateral = normalize(cross(axis, ray));
    float radius = mix(.0011, .0027, seed) * (type == 0.0 ? .76 : 1.0);
    float pixel = 2.0 * viewDepth / (resolution.y * projection.y);
    float width = max(radius, .65 * pixel);
    float halfLength = max(width, radius + .0055 * motionSpeed);
    dropUV = corners[gl_VertexID % 6];
    vec3 p = toDrop + lateral * (dropUV.x * width) + axis * (dropUV.y * halfLength);
    float z = dot(p, frontAxis), n = clipRange.x, f = clipRange.y;
    gl_Position = vec4(dot(p, rightAxis) * projection.x, dot(p, upAxis) * projection.y,
                       ((f + n) * z - 2.0 * f * n) / (f - n), z);

    float lod = prefilteredSky ? 1.0 : 0.0;
    vec3 overcast = textureLod(skyLighting, vec3(.5, .15, 3.0), lod).rgb;
    vec3 toFire = texelFetch(fireLights, ivec2(4, 0), 0).xyz - center;
    vec3 fire = texelFetch(fireLights, ivec2(4, 1), 0).rgb;
    dropLight = overcast * stormTint * mix(3.3, 5.3, seed) + fire * .28 / (.42 + dot(toFire, toFire));
    float life = age / ageLimit;
    coverage = smoothstep(0.0, .12, life) * (1.0 - smoothstep(.69, 1.0, life))
             * (1.0 - smoothstep(6.0, 10.0, range)) * min(radius / width, 1.0)
             * (type == 0.0 ? .49 : .77);
}
