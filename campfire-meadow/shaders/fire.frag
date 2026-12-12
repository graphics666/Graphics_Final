#version 430 core
layout(binding = 0) uniform sampler2D solarShadow;
layout(binding = 1) uniform sampler3D fluidField;
layout(binding = 2) uniform sampler3D fluidLight;
layout(binding = 3) uniform sampler3D flameField;
layout(binding = 4) uniform sampler2DArray skyLighting;
layout(binding = 5) uniform sampler3D smokeNoise;
layout(binding = 6) uniform sampler3D smokeOpticalDepth;
layout(binding = 8) uniform samplerCube fireShadow;
layout(binding = 9) uniform sampler2D scenery;
layout(binding = 10) uniform sampler2D sceneDepth;
layout(binding = 15) uniform sampler2D fireLights;

uniform vec2 resolution, projection, clipRange;
uniform vec3 eye, rightAxis, upAxis, frontAxis, moonDirection;
uniform vec3 skyWeights, skyAngles, directLight, shadowDirection;
uniform vec3 duskSky, stormTint;
uniform vec3 cloudShadow;
uniform vec3 fluidMin, fluidMax, flameMin, flameMax;
uniform vec3 cacheMin, cacheMax;
uniform float fluidTime, fluidSmokeWeight;
uniform bool cachedFire, prefilteredSky;
uniform vec2 skyWeather;
uniform float hearthGlow;
out vec4 color;

float hash(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(.06711056, .00583715))));
}

float viewDepth(float depth) {
    return clipRange.x * clipRange.y / (clipRange.y - depth * (clipRange.y - clipRange.x));
}

float hg(float g, float mu) {
    float g2 = g * g;
    return (1.0 - g2) / (12.56637 * pow(max(.02, 1.0 + g2 - 2.0 * g * mu), 1.5));
}

vec3 smokeSky() {
    float lod = prefilteredSky ? 1.0 : 0.0;
    vec3 clear = vec3(0.0);
    if (skyWeather.x < 1.0) {
        for (int i = 0; i < 3; ++i) {
            if (skyWeights[i] > .001) {
                vec3 light = textureLod(skyLighting, vec3(.5 + skyAngles[i] / 6.2831853, .11, float(i)), lod).rgb;
                if (i == 1 && duskSky.x > .001) {
                    vec3 afterglow = textureLod(skyLighting, vec3(.5 + duskSky.y / 6.2831853, .11, 4.0), lod).rgb;
                    light = mix(light, afterglow, duskSky.x);
                }
                clear += skyWeights[i] * light;
            }
        }
    }
    if (skyWeather.x <= 0.0) return clear;
    vec3 storm = textureLod(skyLighting, vec3(.5, .11, 3.0), lod).rgb;
    return mix(clear, storm * stormTint * (1.0 - .26 * skyWeather.y), skyWeather.x);
}

vec2 intersectBox(vec3 lo, vec3 hi, vec3 invRay, float opaque) {
    vec3 a = (lo - eye) * invRay;
    vec3 b = (hi - eye) * invRay;
    vec3 near = min(a, b);
    vec3 far = max(a, b);
    return vec2(max(0.0, max(near.x, max(near.y, near.z))), min(opaque, min(far.x, min(far.y, far.z))));
}

// The broad visibility map is baked from the center of the hearth.
float fireAirShadow(vec3 p) {
    vec3 dir = p - vec3(0.0, 1.16, 0.0);
    float major = max(abs(dir.x), max(abs(dir.y), abs(dir.z)));
    if (major < .18) return 1.0;
    float ref = (24.0 - 24.0 * .09 / major) / (24.0 - .09);
    return step(ref - .0035, texture(fireShadow, dir).r);
}

void main() {
    vec2 uv = gl_FragCoord.xy / resolution;
    vec3 back = texture(scenery, uv).rgb;
    if (hearthGlow <= .001) {
        color = vec4(back, 1.0);
        return;
    }
    vec2 screen = (uv * 2.0 - 1.0) / projection;
    vec3 rd = normalize(frontAxis + screen.x * rightAxis + screen.y * upAxis);
    float rayZ = dot(rd, frontAxis);
    float opaque = viewDepth(texture(sceneDepth, uv).r) / rayZ;
    vec3 invRay = mix(vec3(-1.0), vec3(1.0), greaterThanEqual(rd, vec3(0.0))) / max(abs(rd), vec3(1e-5));

    vec3 lightCenter = texelFetch(fireLights, ivec2(4, 0), 0).xyz;
    vec3 lightEnergy = texelFetch(fireLights, ivec2(4, 1), 0).rgb;
    vec3 airGlow = vec3(0.0);
    vec2 air = intersectBox(vec3(-4.8, 0.0, -4.8), vec3(4.8, 4.6, 4.8), invRay, opaque);
    if (air.y > air.x) {
        float airLength = air.y - air.x;
        int airSteps = int(clamp(ceil(airLength * 6.0), 6.0, 22.0));
        float stepSize = airLength / float(airSteps);
        float t = air.x + stepSize * (.15 + .75 * hash(gl_FragCoord.xy + 19.3));
        for (int i = 0; i < airSteps; ++i, t += stepSize) {
            vec3 p = eye + rd * t;
            vec3 toFire = lightCenter - p;
            float d2 = dot(toFire, toFire);
            float heightFade = exp(-max(p.y - .3, 0.0) * .58);
            float grain = textureLod(smokeNoise, p * .22 - vec3(0.0, fluidTime * .05, 0.0), 0.0).g;
            float airDensity = .0085 * heightFade * (.75 + .5 * grain);
            float phase = .32 + .68 * hg(.42, dot(rd, toFire * inversesqrt(max(d2, 1e-4))));
            airGlow += lightEnergy * .14 * fireAirShadow(p) * airDensity * phase / (.55 + d2 * 1.15) * stepSize;
        }
    }

    vec2 volume = intersectBox(fluidMin, fluidMax, invRay, opaque);
    if (volume.y <= volume.x) {
        color = vec4(back + airGlow, 1.0);
        return;
    }

    vec2 flameRange = intersectBox(flameMin, flameMax, invRay, opaque);
    vec3 fluidScale = 1.0 / (fluidMax - fluidMin);
    vec3 flameScale = 1.0 / (flameMax - flameMin);
    float dt = clamp((volume.y - volume.x) / 118.0, .016, .028);
    float jitter = .18 + .64 * hash(gl_FragCoord.xy);
    float trans = 1.0;
    vec3 radiance = vec3(0.0);
    vec3 skyScattering = smokeSky() * 1.32;
    float keyAngle = dot(rd, moonDirection);
    vec3 sunScattering = directLight * (.68 * hg(.55, keyAngle));
    bool solarLight = dot(sunScattering, vec3(1.0)) > .004;
    vec3 lightRight = normalize(cross(-shadowDirection, vec3(0.0, 1.0, 0.0)));
    vec3 lightUp = cross(lightRight, -shadowDirection);
    vec3 shadowStart = vec3(.5 + dot(eye, lightRight) / 88.0, .5 + dot(eye, lightUp) / 88.0,
                            (199.9 - dot(eye, shadowDirection)) / 419.9);
    vec3 shadowRay = vec3(dot(rd, lightRight) / 88.0, dot(rd, lightUp) / 88.0, -dot(rd, shadowDirection) / 419.9);

    // Clip only the loop limits. Keep the original step spacing, sample
    // indices and final partial segment, including for rays starting inside.
    vec2 activeRange = cachedFire ? intersectBox(cacheMin, cacheMax, invRay, volume.y) : volume;
    int firstStep = int(clamp((activeRange.x - volume.x) / dt, 0.0, 360.0));
    for (int i = firstStep; i < 360; ++i) {
        float segmentStart = volume.x + float(i) * dt;
        if (segmentStart >= activeRange.y) break;
        float stepLength = min(dt, volume.y - segmentStart);
        float t = segmentStart + stepLength * jitter;
        vec3 p = eye + rd * t;
        vec3 fluidUV = (p - fluidMin) * fluidScale;
        vec4 flame = vec4(0.0);
        if (t >= flameRange.x && t < flameRange.y)
            flame = textureLod(flameField, (p - flameMin) * flameScale, 0.0);

        float density = textureLod(fluidField, fluidUV, 0.0).r;
        float sigmaSmoke = 0.0;
        vec3 smokeLight = vec3(0.0);
        if (density > .01) {
            if (cachedFire) {
                sigmaSmoke = density * .52 * fluidSmokeWeight;
            } else {
                vec3 flow = p - vec3(.10, .78, .035) * fluidTime;
                float erosion = textureLod(smokeNoise, flow * .64, 0.0).a;
                float dilute = smoothstep(.37, 1.32, p.y) * (1.0 - smoothstep(4.2, fluidMax.y, p.y));
                sigmaSmoke = max(density - .085 - .14 * erosion, 0.0) * dilute * .38 * fluidSmokeWeight;
            }
            if (sigmaSmoke > .001) {
                vec3 toFire = lightCenter - p;
                float d2 = dot(toFire, toFire);
                float phase = .48 + .52 * hg(.32, dot(rd, toFire * inversesqrt(max(d2, 1e-4))));
                vec3 localScattering = textureLod(fluidLight, fluidUV, 0.0).rgb * .075;
                vec3 transmission = exp(-textureLod(smokeOpticalDepth, fluidUV, 0.0).rgb);
                vec3 directScattering = lightEnergy * .075 * phase * transmission.z / (.52 + d2);
                float lit = 1.0;
                if (solarLight) {
                    vec3 samplePos = shadowStart + shadowRay * t;
                    float keyDepth = textureLod(solarShadow, samplePos.xy, 0.0).r;
                    lit = smoothstep(-.00052, .00052, keyDepth - samplePos.z);
                    if (cloudShadow.z > .001) {
                        vec2 point = p.xz + (cloudShadow.y - p.y) * moonDirection.xz / max(.14, moonDirection.y);
                        vec2 uv = clamp(.5 + point * cloudShadow.x, 0.0, 1.0);
                        lit *= 1.0 - cloudShadow.z * textureLod(skyLighting, vec3(uv, 10.0), 0.0).r;
                    }
                }
                float sunsetSmoke = skyWeights.y * (1.0 - duskSky.x) * (1.0 - skyWeather.x)
                                  * smoothstep(.30, 1.85, p.y)
                                  * (.14 + .86 * hg(.36, keyAngle));
                vec3 warmSkyScatter = vec3(1.22, .39, .095) * sunsetSmoke * .20;
                // A fraction of diffuse skylight reaches the smoke from the
                // rest of the hemisphere even when its zenith is occluded.
                smokeLight = localScattering + directScattering
                           + skyScattering * mix(.31, 1.0, transmission.y)
                           + (warmSkyScatter + sunScattering * lit) * transmission.x;
            }
        }

        float sigma = flame.a + sigmaSmoke;
        if (sigma > .0008) {
            float transmitted = exp(-sigma * stepLength);
            radiance += trans * (flame.rgb + sigmaSmoke * smokeLight) * ((1.0 - transmitted) / sigma);
            trans *= transmitted;
            if (trans < .006) break;
        }
    }
    // A few samples locate the hot part of the updraft for background shimmer.
    vec2 heatRange = intersectBox(vec3(-1.65, .45, -1.65), vec3(1.65, 3.7, 1.65), invRay, volume.y);
    heatRange.x = max(heatRange.x, volume.x);
    if (heatRange.y > heatRange.x && trans > .015) {
        float spacing = (heatRange.y - heatRange.x) / 3.0;
        float heatDepth = 0.0, heatColumn = 0.0;
        for (int i = 0; i < 3; ++i) {
            float t = heatRange.x + (float(i) + .5) * spacing;
            vec3 p = eye + rd * t;
            float density = textureLod(fluidField, (p - fluidMin) * fluidScale, 0.0).r;
            float hot = smoothstep(.45, 1.1, p.y) * (1.0 - smoothstep(1.5, 3.7, p.y));
            hot *= 1.0 - smoothstep(.85, 1.65, length(p.xz));
            float heat = min(density, 1.0) * hot * spacing;
            heatDepth += heat * t;
            heatColumn += heat;
        }
        if (heatColumn > .012) {
            float t = heatDepth / heatColumn;
            vec3 hotAir = eye + rd * t;
            vec3 flow = hotAir * vec3(4.1, 2.6, 4.1) - vec3(.08, 1.4, .04) * fluidTime;
            vec2 refraction = textureLod(smokeNoise, flow, 0.0).rg * 2.0 - 1.0;
            float strength = smoothstep(.012, .47, heatColumn) * hearthGlow;
            vec2 shifted = uv + refraction * projection * (.007 * strength / max(t, .8));
            float behind = viewDepth(texture(sceneDepth, shifted).r) - t * rayZ;
            back = mix(back, texture(scenery, shifted).rgb, smoothstep(.035, .24, behind));
        }
    }
    color = vec4(radiance + trans * back + airGlow * (.35 + .65 * trans), 1.0);
}
