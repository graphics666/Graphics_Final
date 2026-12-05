#version 430 core
layout(binding=10) uniform sampler2D sceneDepth;
uniform vec2 resolution,projection,clipRange;
layout(location=0) out vec2 obscurance;

float viewDepth(float d) {
    return clipRange.x * clipRange.y / (clipRange.y - d * (clipRange.y - clipRange.x));
}

vec3 viewPosition(ivec2 pixel) {
    float z = viewDepth(texelFetch(sceneDepth, pixel, 0).r);
    vec2 uv = (vec2(pixel) + .5) / resolution;
    return vec3((uv * 2.0 - 1.0) * z / projection, z);
}

// Choose the derivative on the same surface at silhouettes and thin grass edges.
vec3 surfaceNormal(ivec2 pixel, ivec2 last, vec3 p) {
    vec3 l = p - viewPosition(max(pixel - ivec2(1, 0), ivec2(0)));
    vec3 r = viewPosition(min(pixel + ivec2(1, 0), last)) - p;
    vec3 b = p - viewPosition(max(pixel - ivec2(0, 1), ivec2(0)));
    vec3 t = viewPosition(min(pixel + ivec2(0, 1), last)) - p;
    bool useLeft = pixel.x == last.x || (pixel.x > 0 && abs(l.z) < abs(r.z));
    bool useBelow = pixel.y == last.y || (pixel.y > 0 && abs(b.z) < abs(t.z));
    vec3 n = cross(useLeft ? l : r, useBelow ? b : t);
    n *= inversesqrt(max(dot(n, n), 1e-12));
    return dot(n, -p) < 0.0 ? -n : n;
}

void main() {
    ivec2 last = textureSize(sceneDepth, 0) - 1;
    // Keep the raster location and the fetched depth on the same pixel center.
    // Normalized half-resolution centers land between full-resolution texels.
    ivec2 pixel = min(ivec2(gl_FragCoord.xy) * 2, last);
    vec2 uv = (vec2(pixel) + .5) / resolution;
    vec3 p = viewPosition(pixel);
    if (p.z > 65.0) {
        obscurance = vec2(1.0, p.z);
        return;
    }
    vec3 n = surfaceNormal(pixel, last, p);
    const float radius = .62;
    vec2 screenRadius = radius * projection * .5 / max(p.z, .1);
    float rotation = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) * 6.283185;
    float sum = 0.0;
    for (int i = 0; i < 8; ++i) {
        float angle = float(i) * .78539816 + rotation;
        vec2 axis = vec2(cos(angle), sin(angle));
        for (int j = 0; j < 3; ++j) {
            float reach = (float(j) + .65) / 3.0;
            vec2 sampleUV = uv + axis * screenRadius * reach;
            if (any(lessThan(sampleUV, vec2(0.0))) || any(greaterThan(sampleUV, vec2(1.0)))) continue;
            vec3 delta = viewPosition(min(ivec2(sampleUV * resolution), last)) - p;
            float d2 = dot(delta, delta);
            float range = max(1.0 - d2 / (radius * radius), 0.0);
            sum += max(dot(n, delta) - .018, 0.0) / (d2 + .018) * range * range;
        }
    }
    float ao = clamp(1.0 - sum * (2.1 / 24.0), .26, 1.0);
    obscurance = vec2(mix(ao, 1.0, smoothstep(42.0, 65.0, p.z)), p.z);
}
