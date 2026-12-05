#version 430 core
layout(binding = 10) uniform sampler2D sceneDepth;
uniform vec2 clipRange;
in vec2 dropUV;
flat in vec3 dropLight;
flat in float coverage;
out vec4 color;

void main() {
    float depth = gl_FragCoord.z;
    float scene = texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    if (depth >= scene) discard;
    float n = clipRange.x, f = clipRange.y;
    float gap = n * f * (f - n) * (scene - depth) /
               ((f - scene * (f - n)) * (f - depth * (f - n)));
    float profile = 1.0 - smoothstep(.18, 1.0, dot(dropUV, dropUV));
    color = vec4(dropLight, coverage * profile * smoothstep(0.0, .011, gap));
}
