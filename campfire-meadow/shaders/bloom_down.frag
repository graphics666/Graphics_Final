#version 430 core
layout(binding=0) uniform sampler2D u_Input;
uniform vec2 u_OutResolution;
uniform vec2 u_TexelSize;
uniform int u_IsFirstPass;
uniform float u_Threshold;
out vec4 o_Color;

float luma(vec3 c) { return dot(c, vec3(.2126, .7152, .0722)); }

vec3 karisAverage(vec3 c) { return c / (1.0 + luma(c)); }

vec3 prefilter(vec3 col) {
    if (u_IsFirstPass == 0) return col;
    float lum = luma(col);
    float knee = .65;
    float soft = clamp(lum - u_Threshold + knee, 0.0, 2.0 * knee);
    soft = (soft * soft) / (4.0 * knee + 1e-5);
    float contrib = max(soft, lum - u_Threshold) / max(lum, 1e-5);
    return col * max(contrib, 0.0);
}

void main() {
    vec2 uv = gl_FragCoord.xy / u_OutResolution;
    vec2 t = u_TexelSize;
    vec3 a = prefilter(texture(u_Input, uv + vec2(-2,  2) * t).rgb);
    vec3 b = prefilter(texture(u_Input, uv + vec2( 0,  2) * t).rgb);
    vec3 c = prefilter(texture(u_Input, uv + vec2( 2,  2) * t).rgb);
    vec3 d = prefilter(texture(u_Input, uv + vec2(-2,  0) * t).rgb);
    vec3 e = prefilter(texture(u_Input, uv).rgb);
    vec3 f = prefilter(texture(u_Input, uv + vec2( 2,  0) * t).rgb);
    vec3 g = prefilter(texture(u_Input, uv + vec2(-2, -2) * t).rgb);
    vec3 h = prefilter(texture(u_Input, uv + vec2( 0, -2) * t).rgb);
    vec3 i = prefilter(texture(u_Input, uv + vec2( 2, -2) * t).rgb);

    vec3 j = prefilter(texture(u_Input, uv + vec2(-1,  1) * t).rgb);
    vec3 k = prefilter(texture(u_Input, uv + vec2( 1,  1) * t).rgb);
    vec3 l = prefilter(texture(u_Input, uv + vec2(-1, -1) * t).rgb);
    vec3 m = prefilter(texture(u_Input, uv + vec2( 1, -1) * t).rgb);

    if (u_IsFirstPass == 1) {
        vec3 g0 = karisAverage((a + b + d + e) * .25);
        vec3 g1 = karisAverage((b + c + e + f) * .25);
        vec3 g2 = karisAverage((d + e + g + h) * .25);
        vec3 g3 = karisAverage((e + f + h + i) * .25);
        vec3 g4 = karisAverage((j + k + l + m) * .25);
        o_Color = vec4(max((g0 + g1 + g2 + g3) * .125 + g4 * .5, vec3(0.0)), 1.0);
    } else {
        vec3 res = e * .125 + (a + c + g + i) * .03125 + (b + d + f + h) * .0625 + (j + k + l + m) * .125;
        o_Color = vec4(max(res, vec3(0.0)), 1.0);
    }
}
