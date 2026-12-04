#version 430 core
layout(binding=9) uniform sampler2D frame;
layout(binding=10) uniform sampler2D bloomTex;
uniform vec2 resolution;
out vec4 color;

// AgX view transform; the final pass explicitly encodes the display transfer function.
vec3 agxDefaultContrastApprox(vec3 x) {
    vec3 x2 = x * x;
    vec3 x4 = x2 * x2;
    return + 15.5     * x4 * x2
           - 40.14    * x4 * x
           + 31.96    * x4
           - 6.868    * x2 * x
           + 0.4298   * x2
           + 0.1191   * x
           - 0.00232;
}

vec3 agxToneMap(vec3 val) {
    const mat3 agxMat = mat3(
        0.842479062253094,  0.0423282422610123, 0.0423756549057051,
        0.0784335999999992, 0.878468636469772,  0.0784336,
        0.0792237451477643, 0.0791661274605434, 0.879142973793104
    );
    const mat3 agxMatInv = mat3(
         1.19687900512017,   -0.0528968517574562, -0.0529716355144438,
        -0.0980208811401368,  1.15190312990417,   -0.0980434501171241,
        -0.0990297440797205, -0.0989611768448433,  1.15107367264116
    );
    const float minEv = -12.47393;
    const float maxEv = 4.026069;

    val = max(val, vec3(1e-6));
    val = agxMat * val;
    val = clamp(log2(val), minEv, maxEv);
    val = (val - minEv) / (maxEv - minEv);
    val = agxDefaultContrastApprox(val);
    float luma = dot(val, vec3(.2126, .7152, .0722));
    val = mix(vec3(luma), val, 1.02);
    val = pow(max(val, vec3(0.0)), vec3(1.08));
    val = agxMatInv * val;
    return pow(clamp(val, 0.0, 1.0), vec3(2.2));
}

vec3 linearToSRGB(vec3 x) {
    return mix(12.92 * x, 1.055 * pow(max(x, vec3(0.0)), vec3(1.0 / 2.4)) - .055,
               greaterThan(x, vec3(.0031308)));
}

// Gentle FidelityFX-style Contrast-Adaptive Micro-Sharpening for crisp grass, bark & ridges
vec3 microSharpen(vec2 uv, float amount) {
    vec2 px = 1.0 / resolution;
    vec3 c = texture(frame, uv).rgb;
    vec3 n = texture(frame, uv + vec2(0.0, px.y)).rgb;
    vec3 s = texture(frame, uv - vec2(0.0, px.y)).rgb;
    vec3 e = texture(frame, uv + vec2(px.x, 0.0)).rgb;
    vec3 w = texture(frame, uv - vec2(px.x, 0.0)).rgb;
    vec3 mn = min(c, min(min(n, s), min(e, w)));
    vec3 mx = max(c, max(max(n, s), max(e, w)));
    vec3 sharp = clamp(c + (c * 4.0 - (n + s + e + w)) * amount, mn * .82, mx * 1.18);
    return max(sharp, vec3(0.0));
}

float ditherHash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * .1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z) - .5;
}

void main() {
    vec2 uv = gl_FragCoord.xy / resolution;
    vec3 hdr = microSharpen(uv, .065);
    vec3 bloom = texture(bloomTex, uv).rgb;
    hdr += bloom * .16;

    // Subtle cinema lens vignette & exposure balance
    vec2 dv = uv - .5;
    float vig = 1.0 - .14 * dot(dv, dv);
    hdr *= 1.12 * vig;

    vec3 mapped = linearToSRGB(agxToneMap(hdr));
    // Ultra-fine perceptual film dither eliminates 8-bit dark night-sky banding
    mapped += ditherHash(gl_FragCoord.xy) * (1.2 / 255.0);
    color = vec4(clamp(mapped, 0.0, 1.0), 1.0);
}
