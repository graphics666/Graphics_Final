#version 430 core
layout(binding=10) uniform sampler2D sceneDepth;
uniform vec2 resolution;

in vec2 v_QuadUV;
in float v_LifeRatio;
in float v_Heat;
out vec4 color;

void main() {
    float sceneZ = texture(sceneDepth, gl_FragCoord.xy / resolution).r;
    if (gl_FragCoord.z > sceneZ) discard;

    // Tapered photographic spark streak: hot bright leading head, softly fading tail
    float across = v_QuadUV.x;
    float along  = v_QuadUV.y;
    float core = exp(-across * across * 5.2)
               * (1.0 - smoothstep(.48, 1.0, abs(along)))
               * mix(.25, 1.0, along * .5 + .5);
    if (core < .002) discard;

    vec3 hotCol  = vec3(6.5, 3.4, .85);
    vec3 midCol  = vec3(4.2, 1.15, .12);
    vec3 coolCol = vec3(1.5, .18, .01);
    vec3 col = (v_LifeRatio > .5)
             ? mix(midCol, hotCol, (v_LifeRatio - .5) * 2.0)
             : mix(coolCol, midCol, v_LifeRatio * 2.0);

    float fade = smoothstep(0.0, .16, v_LifeRatio) * smoothstep(1.0, .86, v_LifeRatio);
    color = vec4(col * core * fade * v_Heat, 1.0);
}
