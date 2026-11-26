#version 430 core

in vec2 v_UV;
layout(location = 0) out vec4 FragColor;

uniform vec2 u_Resolution;
uniform float u_Time;
uniform vec3 u_CameraPosition;
uniform vec3 u_CameraRight;
uniform vec3 u_CameraUp;
uniform vec3 u_CameraForward;
uniform float u_TanHalfFov;
uniform float u_Coverage;
uniform float u_Density;
uniform int u_Steps;

const float PI = 3.14159265359;
const vec3 CLOUD_MIN = vec3(-5.8, 1.15, -4.8);
const vec3 CLOUD_MAX = vec3( 5.8, 5.15,  4.8);
const vec3 SUN_DIRECTION = normalize(vec3(-0.48, 0.70, 0.42));

float hash31(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float valueNoise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash31(i + vec3(0, 0, 0));
    float n100 = hash31(i + vec3(1, 0, 0));
    float n010 = hash31(i + vec3(0, 1, 0));
    float n110 = hash31(i + vec3(1, 1, 0));
    float n001 = hash31(i + vec3(0, 0, 1));
    float n101 = hash31(i + vec3(1, 0, 1));
    float n011 = hash31(i + vec3(0, 1, 1));
    float n111 = hash31(i + vec3(1, 1, 1));
    float nx00 = mix(n000, n100, f.x);
    float nx10 = mix(n010, n110, f.x);
    float nx01 = mix(n001, n101, f.x);
    float nx11 = mix(n011, n111, f.x);
    return mix(mix(nx00, nx10, f.y), mix(nx01, nx11, f.y), f.z);
}

float fbm(vec3 p) {
    float result = 0.0;
    float amplitude = 0.56;
    for (int i = 0; i < 5; ++i) {
        result += valueNoise(p) * amplitude;
        p = p * 2.03 + vec3(17.1, 3.7, 11.4);
        amplitude *= 0.5;
    }
    return result / 0.96875;
}

float cloudPuff(vec3 p, vec3 center, vec3 radius) {
    vec3 local = (p - center) / radius;
    float distanceToCenter = length(local);
    return 1.0 - smoothstep(0.52, 1.0, distanceToCenter);
}

vec2 intersectBox(vec3 origin, vec3 direction) {
    vec3 invDirection = 1.0 / direction;
    vec3 nearPoint = (CLOUD_MIN - origin) * invDirection;
    vec3 farPoint = (CLOUD_MAX - origin) * invDirection;
    vec3 t0 = min(nearPoint, farPoint);
    vec3 t1 = max(nearPoint, farPoint);
    float nearDistance = max(max(t0.x, t0.y), t0.z);
    float farDistance = min(min(t1.x, t1.y), t1.z);
    return vec2(max(nearDistance, 0.0), farDistance);
}

float cloudDensity(vec3 p) {
    float height = (p.y - CLOUD_MIN.y) / (CLOUD_MAX.y - CLOUD_MIN.y);
    float heightProfile = smoothstep(0.02, 0.18, height) * (1.0 - smoothstep(0.72, 1.0, height));
    float wind = u_Time * 0.035;
    vec3 q = p + vec3(wind * 1.5, -wind * 0.15, wind * 0.65);

    // A small bank of overlapping puffs gives the cloud a readable macro silhouette.
    float puffs = 0.0;
    puffs = max(puffs, cloudPuff(q, vec3(-3.8, 2.05,  0.7), vec3(1.65, 0.90, 1.70)));
    puffs = max(puffs, cloudPuff(q, vec3(-1.9, 2.24,  0.0), vec3(1.85, 1.05, 1.80)));
    puffs = max(puffs, cloudPuff(q, vec3( 0.15, 2.02, -0.3), vec3(1.90, 0.95, 1.75)));
    puffs = max(puffs, cloudPuff(q, vec3( 2.25, 2.20, -0.6), vec3(1.70, 1.00, 1.65)));
    puffs = max(puffs, cloudPuff(q, vec3( 4.10, 2.42, -0.1), vec3(1.55, 0.86, 1.55)));
    puffs = max(puffs, cloudPuff(q, vec3(-2.85, 3.18,  0.8), vec3(1.55, 1.08, 1.55)));
    puffs = max(puffs, cloudPuff(q, vec3(-0.75, 3.45,  0.2), vec3(1.75, 1.20, 1.65)));
    puffs = max(puffs, cloudPuff(q, vec3( 1.35, 3.18, -0.4), vec3(1.70, 1.10, 1.55)));
    puffs = max(puffs, cloudPuff(q, vec3( 3.20, 3.48, -0.2), vec3(1.45, 1.05, 1.45)));
    puffs = max(puffs, cloudPuff(q, vec3(-0.05, 4.30,  0.1), vec3(1.55, 0.94, 1.45)));

    float macro = fbm(q * vec3(0.42, 0.55, 0.42));
    float breakup = fbm(q * vec3(1.05, 1.25, 1.05) + vec3(wind * 2.5, 0.0, -wind));
    float coverage = smoothstep(mix(0.38, 0.18, u_Coverage), 0.78, macro);
    float body = puffs * coverage;
    body *= mix(0.68, 1.0, smoothstep(0.20, 0.72, breakup));
    body *= 1.35;
    float topFade = 1.0 - smoothstep(0.72, 0.98, height);
    return clamp(body * heightProfile * topFade, 0.0, 1.0);
}

float lightTransmittance(vec3 p) {
    const int SHADOW_STEPS = 8;
    const float shadowDistance = 5.5;
    float opticalDepth = 0.0;
    float stepLength = shadowDistance / float(SHADOW_STEPS);
    vec3 samplePosition = p + SUN_DIRECTION * stepLength * 0.5;
    for (int i = 0; i < SHADOW_STEPS; ++i) {
        if (any(lessThan(samplePosition, CLOUD_MIN)) || any(greaterThan(samplePosition, CLOUD_MAX))) break;
        opticalDepth += cloudDensity(samplePosition) * stepLength * 1.45;
        samplePosition += SUN_DIRECTION * stepLength;
    }
    return exp(-opticalDepth * u_Density);
}

float hgPhase(float cosTheta, float g) {
    float g2 = g * g;
    float denominator = max(1.0 + g2 - 2.0 * g * cosTheta, 0.001);
    return (1.0 - g2) / (4.0 * PI * denominator * sqrt(denominator));
}

vec3 skyColor(vec3 direction) {
    float horizon = clamp(direction.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 sky = mix(vec3(0.008, 0.018, 0.042), vec3(0.055, 0.12, 0.23), pow(horizon, 0.7));
    sky += vec3(0.08, 0.13, 0.20) * pow(max(direction.y, 0.0), 8.0);

    vec3 moonDirection = normalize(vec3(0.42, 0.32, -0.86));
    float moon = smoothstep(0.99965, 0.99994, dot(direction, moonDirection));
    float halo = pow(max(dot(direction, moonDirection), 0.0), 80.0);
    sky += vec3(0.72, 0.82, 1.0) * (moon * 1.8 + halo * 0.18);

    vec3 cell = floor(direction * 850.0);
    float star = step(0.9978, hash31(cell));
    star *= smoothstep(-0.05, 0.28, direction.y);
    sky += vec3(0.68, 0.78, 1.0) * star * (0.4 + 0.7 * hash31(cell + 4.0));
    return sky;
}

void main() {
    vec2 ndc = v_UV * 2.0 - 1.0;
    ndc.x *= u_Resolution.x / u_Resolution.y;
    vec3 rayDirection = normalize(u_CameraForward +
                                  u_CameraRight * ndc.x * u_TanHalfFov +
                                  u_CameraUp * ndc.y * u_TanHalfFov);
    vec3 result = skyColor(rayDirection);
    vec2 hit = intersectBox(u_CameraPosition, rayDirection);

    if (hit.x < hit.y) {
        const float phase = 0.65;
        float stepLength = (hit.y - hit.x) / float(u_Steps);
        vec3 samplePosition = u_CameraPosition + rayDirection * (hit.x + stepLength * 0.5);
        float transmittance = 1.0;
        vec3 cloudLight = vec3(0.0);
        float cosTheta = dot(-rayDirection, SUN_DIRECTION);
        float forwardPhase = hgPhase(cosTheta, 0.62);
        float backwardPhase = hgPhase(cosTheta, -0.20);

        for (int i = 0; i < 160; ++i) {
            if (i >= u_Steps || transmittance < 0.01) break;
            float density = cloudDensity(samplePosition) * u_Density;
            if (density > 0.002) {
                float sunVisibility = lightTransmittance(samplePosition);
                float towardSun = cloudDensity(samplePosition + SUN_DIRECTION * 0.16);
                float lightFacing = clamp(0.48 + (density / u_Density - towardSun) * 5.0, 0.0, 1.0);
                vec3 directLight = vec3(1.0, 0.82, 0.58) * sunVisibility *
                                    (forwardPhase * (0.55 + 2.0 * lightFacing) + backwardPhase * 0.10);
                vec3 ambient = vec3(0.026, 0.045, 0.085) * (0.45 + 0.55 * samplePosition.y / CLOUD_MAX.y);
                float silverEdge = pow(max(1.0 - lightFacing, 0.0), 1.7) * 0.16;
                vec3 lighting = directLight + ambient + vec3(0.18, 0.28, 0.46) * silverEdge;
                float alpha = 1.0 - exp(-density * stepLength * 1.15);
                cloudLight += transmittance * lighting * alpha;
                transmittance *= 1.0 - alpha;
            }
            samplePosition += rayDirection * stepLength;
        }
        result = result * transmittance + cloudLight;
    }

    // A restrained filmic shoulder keeps the moonlit cloud edges bright without bleaching them.
    result = result / (1.0 + result);
    result = pow(max(result, vec3(0.0)), vec3(0.4545));
    FragColor = vec4(result, 1.0);
}
