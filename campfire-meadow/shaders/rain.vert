#version 430 core
layout(binding = 4) uniform sampler2DArray skyLighting;
layout(binding = 15) uniform sampler2D fireLights;
uniform vec3 eye, rightAxis, upAxis, frontAxis;
uniform vec3 moonDirection, directLight, skyWeights, skyAngles;
uniform vec3 duskSky, stormTint;
uniform vec2 clipRange, projection, resolution, skyWeather;
uniform float clockTime, windStrength, rainDrift;
uniform bool prefilteredSky;
out vec2 streakUV;
flat out float coverage;
flat out vec3 dropLight;
flat out vec2 oscillation;

const vec2 quad[6] = vec2[6](vec2(-1,-1), vec2(1,-1), vec2(1,1),
                             vec2(-1,-1), vec2(1,1), vec2(-1,1));

vec3 hash3(float n) {
    vec3 p = fract(n * vec3(.1031, .0973, .1099));
    p += dot(p, p.yzx + 19.19);
    return fract((p.xxy + p.yzz) * p.zyx);
}

vec3 refractedSky(vec3 ray) {
    // A streak integrates a broad patch of sky, including radiance from above
    // the drop. The diffuse environment layers give a stable low-frequency fit.
    vec3 direction = normalize(vec3(ray.x, .92 + .44 * ray.y, ray.z));
    float u = atan(direction.z, direction.x) / 6.2831853 + .5;
    float v = acos(clamp(direction.y, -1.0, 1.0)) / 3.14159265;
    float lod = prefilteredSky ? 1.0 : 0.0;
    vec3 clear = vec3(0.0);
    if (skyWeather.x < 1.0) {
        for (int i = 0; i < 3; ++i) {
            if (skyWeights[i] > .001) {
                vec3 light = textureLod(skyLighting, vec3(u + skyAngles[i] / 6.2831853, v, float(i)), lod).rgb;
                if (i == 1 && duskSky.x > .001) {
                    vec3 afterglow = textureLod(skyLighting, vec3(u + duskSky.y / 6.2831853, v, 4.0), lod).rgb;
                    light = mix(light, afterglow, duskSky.x);
                }
                clear += skyWeights[i] * light;
            }
        }
    }
    vec3 storm = textureLod(skyLighting, vec3(u, v, 3.0), lod).rgb * stormTint;
    return mix(clear, storm * (1.0 - .26 * skyWeather.y), skyWeather.x);
}

void main() {
    float id = float(gl_InstanceID) + 1.0;
    vec3 random = hash3(id);
    vec3 shape = hash3(id + 5930.7);
    vec3 span = vec3(27.0, 13.0, 27.0);
    vec3 origin = vec3(floor(eye.x / 5.0) * 5.0 - 12.0, eye.y - 5.0,
                       floor(eye.z / 5.0) * 5.0 - 12.0);
    float size = pow(shape.x, 1.7);
    float radius = mix(.00046, .00265, size);
    float fallSpeed = mix(3.2, 8.5, sqrt(size));
    vec2 driftAxis = vec2(.53, .27);
    float gustPhase = clockTime * 1.9 + random.y * 6.2831853;
    vec2 gustAxis = vec2(-.11, .21);
    vec2 drift = driftAxis * rainDrift + gustAxis * sin(gustPhase);
    vec2 velocityXZ = driftAxis * windStrength + gustAxis * (1.9 * cos(gustPhase));
    vec3 velocity = vec3(velocityXZ.x, -fallSpeed, velocityXZ.y);
    vec3 travel = vec3(drift.x, -fallSpeed * clockTime, drift.y);
    vec3 center = origin + mod(span * random + travel - origin, span);
    vec3 toDrop = center - eye;
    float range = length(toDrop);
    float viewZ = dot(toDrop, frontAxis);
    if (range <= .65 || range >= 18.0 || viewZ < clipRange.x - .12) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    vec3 ray = toDrop / max(range, .001);
    vec3 motion = velocity - ray * dot(ray, velocity);
    vec3 axis = motion / max(length(motion), .001);
    vec3 lateral = cross(axis, -ray);
    lateral /= max(length(lateral), .001);
    float pixelWidth = 2.0 * max(viewZ, .05) / (resolution.y * projection.y);
    float halfWidth = max(radius, pixelWidth * .81);
    float halfLength = max(radius + length(motion) * .0083, halfWidth);
    vec2 corner = quad[gl_VertexID];
    vec3 p = center + lateral * (corner.x * halfWidth) + axis * (corner.y * halfLength);
    vec3 v = p - eye;
    float z = dot(v, frontAxis), near = clipRange.x, far = clipRange.y;
    gl_Position = vec4(dot(v, rightAxis) * projection.x, dot(v, upAxis) * projection.y,
                       ((far + near) * z - 2.0 * far * near) / (far - near), z);
    streakUV = corner;
    coverage = smoothstep(.65, 1.9, range) * (1.0 - smoothstep(9.0, 18.0, range))
             * (radius / halfWidth) * mix(.42, 1.0, shape.z) * mix(.60, 1.0, sqrt(size));
    oscillation = vec2(random.x * 6.2831853 + clockTime * mix(110.0, 194.0, shape.y),
                       smoothstep(.72 * pixelWidth, 1.8 * pixelWidth, radius));

    float forward = max(dot(ray, moonDirection), 0.0);
    vec3 sky = refractedSky(ray);
    vec3 key = directLight * (.025 + .19 * pow(forward, 8.0));
    vec3 toFire = texelFetch(fireLights, ivec2(4, 0), 0).xyz - center;
    vec3 fire = texelFetch(fireLights, ivec2(4, 1), 0).rgb;
    dropLight = sky * 3.15 + key + fire * .26 / (.6 + dot(toFire, toFire));
}
