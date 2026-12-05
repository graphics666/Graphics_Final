#version 430 core
layout(binding = 10) uniform sampler2D sceneDepth;
uniform vec2 resolution, clipRange;
uniform float rainAmount;
in vec2 streakUV;
flat in float coverage;
flat in vec3 dropLight;
flat in vec2 oscillation;
out vec4 color;

void main() {
    float scene = texture(sceneDepth, gl_FragCoord.xy / resolution).r;
    float depth = gl_FragCoord.z;
    if (depth >= scene) discard;
    float n = clipRange.x, f = clipRange.y;
    float gap = n * f * (f - n) * (scene - depth) /
                ((f - scene * (f - n)) * (f - depth * (f - n)));
    float width = 1.0 - smoothstep(.08, 1.0, abs(streakUV.x));
    float exposure = 1.0 - smoothstep(.58, 1.0, abs(streakUV.y));
    float glint = 1.0 + .29 * oscillation.y * cos(oscillation.x + streakUV.y * 5.1);
    float opacity = rainAmount * coverage * width * exposure * smoothstep(0.0, .10, gap);
    color = vec4(dropLight * glint, opacity * .72);
}
