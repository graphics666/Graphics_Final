#version 430 core
layout(binding=9) uniform sampler2D scenery;
layout(binding=10) uniform sampler2D sceneDepth;
layout(binding=11) uniform sampler2D ambientLight;
layout(binding=12) uniform sampler2D directFireLight;
layout(binding=13) uniform sampler2D obscurance;
layout(binding=14) uniform sampler2D atmosphere;
layout(binding=15) uniform sampler2D fireLights;
uniform vec2 resolution,projection,clipRange;
uniform vec3 eye,rightAxis,upAxis,frontAxis,moonDirection;
uniform bool mirrorView;
uniform float waterLevel;
out vec4 color;

float viewDepth(float d) {
    return clipRange.x * clipRange.y / (clipRange.y - d * (clipRange.y - clipRange.x));
}

vec3 viewPosition(vec2 uv) {
    float z = viewDepth(texture(sceneDepth, uv).r);
    return vec3((uv * 2.0 - 1.0) * z / projection, z);
}

vec3 surfaceNormal(vec2 uv, vec3 p) {
    vec2 px = 1.0 / resolution;
    vec3 l = p - viewPosition(uv - vec2(px.x, 0.0));
    vec3 r = viewPosition(uv + vec2(px.x, 0.0)) - p;
    vec3 b = p - viewPosition(uv - vec2(0.0, px.y));
    vec3 t = viewPosition(uv + vec2(0.0, px.y)) - p;
    vec3 n = cross(abs(l.z) < abs(r.z) ? l : r, abs(b.z) < abs(t.z) ? b : t);
    n *= inversesqrt(max(dot(n, n), 1e-12));
    return dot(n, -p) < 0.0 ? -n : n;
}

float filteredAO(vec2 uv, float z) {
    ivec2 last = textureSize(obscurance, 0) - 1;
    vec2 texel = (uv * resolution - .5) * .5;
    ivec2 origin = ivec2(floor(texel));
    vec2 blend = fract(texel);
    float sum = 0.0, weights = 0.0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 tap = clamp(origin + ivec2(x, y), ivec2(0), last);
            vec2 sampleAO = texelFetch(obscurance, tap, 0).rg;
            vec2 bilinear = mix(1.0 - blend, blend, vec2(x, y));
            float w = bilinear.x * bilinear.y * exp(-abs(sampleAO.y - z) * 28.0 / (1.0 + z * .04));
            sum += sampleAO.x * w;
            weights += w;
        }
    }
    return weights > .001 ? sum / weights : 1.0;
}

float airPath(vec2 uv, float viewZ) {
    vec2 screen = (uv * 2.0 - 1.0) / projection;
    float rayScale = sqrt(1.0 + dot(screen, screen));
    float start = 0.0;
    if (mirrorView) {
        float y = (frontAxis.y + screen.x * rightAxis.y + screen.y * upAxis.y) / rayScale;
        start = (waterLevel - eye.y) / max(y, .0001);
    }
    return max(0.0, min(viewZ * rayScale, 264.0) - start);
}

vec4 filteredAtmosphere(vec2 uv, float z) {
    ivec2 size = textureSize(atmosphere, 0);
    vec2 texel = uv * vec2(size) - .5;
    ivec2 origin = ivec2(floor(texel));
    vec2 blend = fract(texel);
    float targetPath = airPath(uv, z);
    vec4 sum = vec4(0.0);
    float weights = 0.0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            ivec2 tap = clamp(origin + ivec2(x, y), ivec2(0), size - 1);
            vec2 sampleUV = (vec2(tap) + .5) / vec2(size);
            float sampleZ = viewDepth(texture(sceneDepth, sampleUV).r);
            float gap = abs(sampleZ - z) / (.21 + .052 * z);
            vec2 bilinear = mix(1.0 - blend, blend, vec2(x, y));
            float w = bilinear.x * bilinear.y / (1.0 + gap * gap * gap);
            vec4 fog = texelFetch(atmosphere, tap, 0);
            float ratio = clamp(targetPath / max(.01, airPath(sampleUV, sampleZ)), 0.0, 2.5);
            // Rescale opacity by path length when a thin silhouette has no matching low-resolution depth.
            if (abs(ratio - 1.0) > .014) {
                float t = pow(clamp(fog.a, .001, 1.0), ratio);
                fog = vec4(fog.rgb * (fog.a > .9994 ? ratio : (1.0 - t) / (1.0 - fog.a)), t);
            }
            sum += fog * w;
            weights += w;
        }
    }
    return sum / max(weights, 1e-18);
}

vec3 toView(vec3 direction) {
    return vec3(dot(direction, rightAxis), dot(direction, upAxis), dot(direction, frontAxis));
}

// Use a shorter, finer ray to resolve small daylight contacts below the
// directional map's texel size. The fire still needs its longer reach.
float contactShadow(vec3 origin, vec3 direction, float reach, int steps, float thickness) {
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    float shadow = 0.0;
    for (int i = 0; i < steps; ++i) {
        float f = (float(i) + .5 + jitter * .5) / float(steps);
        float t = reach * f * f;
        vec3 q = origin + direction * t;
        if (q.z < clipRange.x) break;
        vec2 sampleUV = q.xy * projection / q.z * .5 + .5;
        if (any(lessThan(sampleUV, vec2(.001))) || any(greaterThan(sampleUV, vec2(.999)))) break;
        float gap = (q.z - viewDepth(textureLod(sceneDepth, sampleUV, 0.0).r)) / thickness;
        float hit = smoothstep(.012, .035, gap) * (1.0 - smoothstep(.075, .14, gap));
        shadow = max(shadow, hit * .82 * (1.0 - f * .22));
    }
    return shadow;
}

void main() {
    vec2 uv = gl_FragCoord.xy / resolution;
    vec3 scene = texture(scenery, uv).rgb;
    float depth = texture(sceneDepth, uv).r;
    float z = viewDepth(depth);
    if (!mirrorView && depth <= .999999) {
        vec3 p = vec3((uv * 2.0 - 1.0) * z / projection, z);
        vec3 ambient = z < 65.0 ? texture(ambientLight, uv).rgb : vec3(0.0);
        if (z < 35.0) {
            vec4 fire = texture(directFireLight, uv);
            bool fireContact = dot(fire.rgb, vec3(1.0)) > .004;
            // Only fully covered, non-emissive receivers can safely recover
            // directional light by subtraction after the MSAA resolve.
            vec3 key = max(scene - ambient - fire.rgb, vec3(0.0));
            bool sunContact = z < 12.0 && fire.a > .999 && dot(key, vec3(1.0)) > .035;
            if (fireContact || sunContact) {
                vec3 n = surfaceNormal(uv, p);
                if (sunContact) {
                    float shade = contactShadow(p + n * .006, toView(moonDirection), .18, 8, .53);
                    scene -= key * shade * (1.0 - smoothstep(7.0, 12.0, z));
                }
                if (fireContact) {
                    vec3 d = toView(texelFetch(fireLights, ivec2(4, 0), 0).xyz - eye) - p;
                    float dist = length(d);
                    if (dist > .15) {
                        float shade = contactShadow(p + n * .018, d / dist, min(.65, dist - .15), 14, 1.0);
                        scene -= fire.rgb * shade * (1.0 - smoothstep(22.0, 35.0, z));
                    }
                }
            }
        }
        if (z < 65.0) scene -= ambient * (1.0 - filteredAO(uv, z));
        scene = max(scene, vec3(0.0));
    }
    vec4 fog = filteredAtmosphere(uv, z);
    color = vec4(scene * fog.a + fog.rgb, 1.0);
}
