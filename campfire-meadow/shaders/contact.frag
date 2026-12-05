#version 430 core
layout(binding=9) uniform sampler2D scenery;
layout(binding=10) uniform sampler2D sceneDepth;
layout(binding=11) uniform sampler2D ambientLight;
layout(binding=12) uniform sampler2D directFireLight;
layout(binding=13) uniform sampler2D obscurance;
layout(binding=14) uniform sampler2D atmosphere;
layout(binding=15) uniform sampler2D fireLights;
uniform vec2 resolution,projection,clipRange;
uniform vec3 eye,rightAxis,upAxis,frontAxis;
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

// Short rays recover sub-texel grass, pebble and split-wood contacts each frame.
float contactVisibility(vec2 uv, vec3 p) {
    vec3 d = texelFetch(fireLights, ivec2(4, 0), 0).xyz - eye;
    vec3 lightView = vec3(dot(d, rightAxis), dot(d, upAxis), dot(d, frontAxis));
    vec3 toLight = lightView - p;
    float lightDist = length(toLight);
    float reach = min(.65, lightDist - .15);
    if (reach <= 0.0) return 1.0;
    vec3 direction = toLight / lightDist;
    vec3 origin = p + surfaceNormal(uv, p) * .018;
    float jitter = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715))));
    float visibility = 1.0;
    for (int i = 0; i < 14; ++i) {
        float f = (float(i) + .5 + jitter * .5) / 14.0;
        float t = reach * f * f;
        vec3 q = origin + direction * t;
        if (q.z < clipRange.x) break;
        vec2 sampleUV = q.xy * projection / q.z * .5 + .5;
        if (any(lessThan(sampleUV, vec2(.001))) || any(greaterThan(sampleUV, vec2(.999)))) break;
        float gap = q.z - viewDepth(texture(sceneDepth, sampleUV).r);
        float hit = smoothstep(.012, .035, gap) * (1.0 - smoothstep(.075, .14, gap));
        visibility = min(visibility, 1.0 - hit * .82 * (1.0 - f * .22));
    }
    return mix(visibility, 1.0, smoothstep(22.0, 35.0, p.z));
}

void main() {
    vec2 uv = gl_FragCoord.xy / resolution;
    vec3 scene = texture(scenery, uv).rgb;
    float depth = texture(sceneDepth, uv).r;
    float z = viewDepth(depth);
    if (!mirrorView && depth <= .999999) {
        vec3 p = vec3((uv * 2.0 - 1.0) * z / projection, z);
        if (z < 65.0)
            scene -= texture(ambientLight, uv).rgb * (1.0 - filteredAO(uv, z));
        if (z < 35.0) {
            vec3 fire = texture(directFireLight, uv).rgb;
            if (dot(fire, vec3(1.0)) > .004)
                scene -= fire * (1.0 - contactVisibility(uv, p));
        }
        scene = max(scene, vec3(0.0));
    }
    vec4 fog = filteredAtmosphere(uv, z);
    color = vec4(scene * fog.a + fog.rgb, 1.0);
}
