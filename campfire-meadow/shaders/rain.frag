#version 430 core
layout(binding = 10) uniform sampler2D sceneDepth;
uniform vec2 resolution;
uniform vec3 rainColor;
uniform float rainAmount;
in vec2 streakUV;
in float fade;
out vec4 color;

void main() {
    float scene = texture(sceneDepth, gl_FragCoord.xy / resolution).r;
    if (gl_FragCoord.z > scene) discard;
    float width = 1.0 - smoothstep(.05, 1.0, abs(streakUV.x));
    float length = 1.0 - smoothstep(.05, 1.0, abs(streakUV.y));
    color = vec4(rainColor, rainAmount * width * length * fade * .32);
}
