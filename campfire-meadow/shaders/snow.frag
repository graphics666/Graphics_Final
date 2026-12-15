#version 430 core
layout(binding=10) uniform sampler2D sceneDepth;
in vec2 flakeUV;
flat in vec4 light;
out vec4 color;

void main() {
    if (gl_FragCoord.z >= texelFetch(sceneDepth, ivec2(gl_FragCoord.xy), 0).r) discard;
    color = vec4(light.rgb, light.a * (1.0 - smoothstep(.08, 1.0, dot(flakeUV, flakeUV))));
}
