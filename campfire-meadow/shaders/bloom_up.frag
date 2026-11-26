#version 430 core
layout(binding=0) uniform sampler2D u_LowMip;
layout(binding=1) uniform sampler2D u_HighMip;
uniform vec2 u_OutResolution;
uniform vec2 u_TexelSize;
uniform float u_FilterRadius;
out vec4 o_Color;

void main() {
    vec2 uv = gl_FragCoord.xy / u_OutResolution;
    vec2 r = u_TexelSize * u_FilterRadius;
    vec3 a = texture(u_LowMip, uv + vec2(-r.x,  r.y)).rgb;
    vec3 b = texture(u_LowMip, uv + vec2( 0.0,  r.y)).rgb;
    vec3 c = texture(u_LowMip, uv + vec2( r.x,  r.y)).rgb;
    vec3 d = texture(u_LowMip, uv + vec2(-r.x,  0.0)).rgb;
    vec3 e = texture(u_LowMip, uv).rgb;
    vec3 f = texture(u_LowMip, uv + vec2( r.x,  0.0)).rgb;
    vec3 g = texture(u_LowMip, uv + vec2(-r.x, -r.y)).rgb;
    vec3 h = texture(u_LowMip, uv + vec2( 0.0, -r.y)).rgb;
    vec3 i = texture(u_LowMip, uv + vec2( r.x, -r.y)).rgb;

    vec3 upsampled = (e * 4.0 + (b + d + f + h) * 2.0 + (a + c + g + i)) * (1.0 / 16.0);
    vec3 high = texture(u_HighMip, uv).rgb;
    o_Color = vec4(high + upsampled * .84, 1.0);
}
