#version 430 core

layout(binding=0) uniform sampler3D noiseAtlas;
layout(binding=1) uniform sampler2D shadowNear;
layout(binding=2) uniform sampler2D shadowFar;
layout(binding=4) uniform sampler2DArray skyLighting;
layout(binding=10) uniform sampler2D sceneDepth;

uniform vec2 projection, clipRange, fogResolution, skyWeather;
uniform vec3 eye, rightAxis, upAxis, frontAxis, moonDirection;
uniform vec3 shadowDirection, directLight, skyWeights, skyAngles;
uniform vec3 duskSky, stormTint, sunDirection;
uniform vec3 cloudShadow;
uniform float clockTime, windStrength, waterLevel;
uniform bool prefilteredSky, mirrorView;
out vec4 color;

const float PI = 3.14159265;

vec3 skyFill(vec3 ray) {
    vec3 d = normalize(vec3(ray.x, max(ray.y, -.26) + .12, ray.z));
    float u = atan(d.z, d.x) / (2.0 * PI) + .5;
    float v = acos(clamp(d.y, -1.0, 1.0)) / PI;
    float lod = prefilteredSky ? 1.0 : 0.0;
    vec3 clear = vec3(0.0);
    if (skyWeather.x < 1.0) {
        for (int i = 0; i < 3; ++i) {
            if (skyWeights[i] > .001) {
                vec3 radiance = textureLod(skyLighting, vec3(u + skyAngles[i] / (2.0 * PI), v, float(i)), lod).rgb;
                if (i == 1) {
                    float lowSky = exp(-max(d.y - .15, 0.0) * 5.2);
                    float towardSunset = pow(max(0.0, dot(d, sunDirection)), 4.8);
                    float warmBand = lowSky * (.10 + .90 * towardSunset);
                    radiance *= mix(vec3(.71, .88, 1.22),
                                    mix(vec3(1.79, .64, .56), vec3(2.67, .87, .27),
                                        smoothstep(.075, .33, dot(radiance, vec3(.2126, .7152, .0722)))),
                                    warmBand);
                    radiance += vec3(.52, .133, .025) * (1.0 - smoothstep(.082, .36, d.y)) * towardSunset;
                    if (duskSky.x > .001) {
                        vec3 afterglow = textureLod(skyLighting, vec3(u + duskSky.y / (2.0 * PI), v, 4.0), lod).rgb;
                        radiance = mix(radiance, afterglow, duskSky.x);
                    }
                }
                clear += skyWeights[i] * radiance;
            }
        }
    }
    if (skyWeather.x <= 0.0) return clear;
    vec3 storm = textureLod(skyLighting, vec3(u, v, 3.0), lod).rgb;
    return mix(clear, storm * stormTint * (1.0 - .26 * skyWeather.y), skyWeather.x);
}

float phaseHG(float g, float mu) {
    float shape = 1.0 + g * g - 2.0 * g * mu;
    return (1.0 - g * g) / (4.0 * PI * shape * sqrt(shape));
}

float cascadeVisibility(sampler2D map, vec3 p, float extent, vec2 jitter) {
    vec2 uv = .5 + p.xy / (2.0 * extent);
    vec2 px = 1.0 / vec2(textureSize(map, 0));
    if (any(lessThan(uv, 2.0 * px)) || any(greaterThan(uv, 1.0 - 2.0 * px)) || p.z >= 1.0) return 1.0;
    vec2 offset = px * jitter;
    float a = textureLod(map, uv + offset, 0.0).r;
    float b = textureLod(map, uv - offset, 0.0).r;
    return .5 * (smoothstep(-.00046, .00046, a - p.z) + smoothstep(-.00046, .00046, b - p.z));
}

float visibility(vec3 p, vec2 jitter) {
    float edge = max(abs(p.x), abs(p.y));
    if (edge < 38.0) return cascadeVisibility(shadowNear, p, 44.0, jitter);
    float distant = cascadeVisibility(shadowFar, p, 185.0, jitter);
    if (edge > 43.0) return distant;
    return mix(cascadeVisibility(shadowNear, p, 44.0, jitter), distant, smoothstep(38.0, 43.0, edge));
}

void main() {
    vec2 uv = gl_FragCoord.xy / fogResolution;
    vec2 screen = (uv * 2.0 - 1.0) / projection;
    vec3 ray = normalize(frontAxis + screen.x * rightAxis + screen.y * upAxis);
    float depth = textureLod(sceneDepth, uv, 0.0).r;
    float z = clipRange.x * clipRange.y / (clipRange.y - depth * (clipRange.y - clipRange.x));
    float end = min(z / dot(ray, frontAxis), 264.0);
    float start = mirrorView ? (waterLevel - eye.y) / max(ray.y, .0001) : 0.0;
    float distance = end - start;
    if (distance <= .0001) {
        color = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    float day = 1.0 - skyWeights.z;
    vec3 ambient = skyFill(ray) * mix(.72, .90, day);
    float clearDay = skyWeights.x * (1.0 - skyWeather.x);
    ambient *= mix(vec3(1.0), vec3(.42, .67, 1.09), clearDay);
    ambient *= mix(vec3(1.0), vec3(1.16, 1.34, 1.76), skyWeights.z);
    float mu = dot(ray, moonDirection);
    float goldenHour = skyWeights.y * (1.0 - duskSky.x);
    vec3 beam = directLight * phaseHG(.59, mu) * mix(.33, .59, goldenHour) * (1.0 - .65 * skyWeather.y);
    bool castShadows = dot(beam, vec3(1.0)) > .005;
    vec3 lightRight = normalize(cross(-shadowDirection, vec3(0.0, 1.0, 0.0)));
    vec3 lightUp = cross(lightRight, -shadowDirection);
    vec3 shadowStart = vec3(dot(eye, lightRight), dot(eye, lightUp), (199.9 - dot(eye, shadowDirection)) / 419.9);
    vec3 shadowRay = vec3(dot(ray, lightRight), dot(ray, lightUp), -dot(ray, shadowDirection) / 419.9);
    vec2 cloudSlope = moonDirection.xz / max(.14, moonDirection.y);
    vec2 cloudStart = .5 + (eye.xz + (cloudShadow.y - eye.y) * cloudSlope) * cloudShadow.x;
    vec2 cloudRay = (ray.xz - ray.y * cloudSlope) * cloudShadow.x;
    bool castClouds = castShadows && cloudShadow.z > .001;

    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    vec2 taps = vec2(cos(jitter * 2.0 * PI), sin(jitter * 2.0 * PI)) * 1.24;
    vec2 drift = vec2(.010, .005) * windStrength * clockTime;
    int steps = int(clamp(13.0 + .113 * distance, 13.0, 42.0));
    float trans = 1.0;
    float litScatter = 0.0;
    float prev = start;
    for (int i = 1; i <= steps; ++i) {
        float f = float(i) / float(steps);
        float next = start + distance * f * (.29 + .71 * f);
        float t = mix(prev, next, .14 + .72 * fract(jitter + float(i) * .618034));
        vec3 p = eye + ray * t;
        float height = max(p.y, 0.0);
        vec3 noiseUVW = vec3(p.xz * .019 - drift, p.y * .052);
        float clouds = textureLod(noiseAtlas, noiseUVW, 0.0).g;
        float basin = smoothstep(5.0, 41.0, length(p.xz));
        float mistTop = mix(3.3, 7.2, clouds);
        float mist = exp(-height / mistTop) * basin * (.21 + 1.15 * clouds * clouds);
        // Clear air above the valley floor keeps distant rock faces legible.
        float haze = mix(.00245, .00173, day) * exp(-height / 57.0)
                   * (1.0 - .38 * clearDay * smoothstep(4.0,24.0,height));
        float wetAir = .00360 * skyWeather.y * exp(-height / 25.0);
        float sigma = haze + wetAir + mist * (.0023 + .0062 * skyWeather.y + .0026 * goldenHour);
        float stepT = exp(-sigma * (next - prev));
        if (castShadows) {
            float lit = visibility(shadowStart + shadowRay * t, taps);
            if (castClouds && p.y < cloudShadow.y) {
                vec2 cloudUV = clamp(cloudStart + cloudRay * t, 0.0, 1.0);
                lit *= 1.0 - cloudShadow.z * textureLod(skyLighting, vec3(cloudUV, 10.0), 0.0).r;
            }
            litScatter += trans * (1.0 - stepT) * lit;
        }
        trans *= stepT;
        prev = next;
    }
    float opacity = 1.0 - trans;
    vec3 scatter = ambient * opacity + beam * (castShadows ? litScatter : opacity);
    color = vec4(scatter, trans);
}
