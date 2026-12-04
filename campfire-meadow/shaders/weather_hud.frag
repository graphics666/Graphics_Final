#version 430 core
layout(binding = 0) uniform sampler2D labels;

uniform vec2 resolution, windowSize, panelOrigin, values;
uniform float panelScale;
uniform int focus;
out vec4 color;

float roundRect(vec2 p, vec2 halfSize, float radius) {
    vec2 q = abs(p) - halfSize + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

void main() {
    const vec2 panelSize = vec2(300.0, 159.0);
    vec2 screen = gl_FragCoord.xy / resolution;
    vec2 p = (vec2(screen.x, 1.0 - screen.y) * windowSize - panelOrigin) / panelScale;
    float aa = .8 / panelScale;
    float edge = roundRect(p - panelSize * .5, panelSize * .5, 12.0);
    if (edge > aa) discard;
    vec3 rgb = mix(vec3(.061, .082, .095), vec3(.19, .25, .27), smoothstep(-2.1, 0.0, edge));
    rgb = mix(rgb, vec3(.24, .31, .31), 1.0 - smoothstep(.35, 1.3, abs(p.y - 79.5)));

    for (int i = 0; i < 2; ++i) {
        float y = 47.0 + 74.0 * float(i);
        float end = mix(20.0, 280.0, values[i]);
        vec3 accent = i == 0 ? vec3(.98, .69, .37) : vec3(.53, .84, .87);
        float track = length(vec2(p.x - clamp(p.x, 20.0, 280.0), p.y - y));
        float fill = length(vec2(p.x - clamp(p.x, 20.0, end), p.y - y));
        rgb = mix(rgb, vec3(.24, .32, .35), 1.0 - smoothstep(2.45, 2.45 + aa, track));
        rgb = mix(rgb, accent, 1.0 - smoothstep(2.45, 2.45 + aa, fill));
        float middle = length(p - vec2(150.0, y));
        rgb = mix(rgb, vec3(.56, .65, .66), 1.0 - smoothstep(2.7, 2.7 + aa, middle));
        float knob = length(p - vec2(end, y));
        if (focus == i)
            rgb = mix(rgb, accent * .52, 1.0 - smoothstep(10.0, 10.0 + aa, knob));
        rgb = mix(rgb, accent, 1.0 - smoothstep(6.8, 6.8 + aa, knob));
        rgb = mix(rgb, vec3(.96, .97, .94), 1.0 - smoothstep(4.4, 4.4 + aa, knob));
    }
    float text = texture(labels, p / panelSize).r;
    bool heading = p.y < 36.0 || (p.y >= 83.0 && p.y < 110.0);
    rgb = mix(rgb, heading ? vec3(.96, .96, .93) : vec3(.64, .73, .74), text);
    color = vec4(rgb, .94 * (1.0 - smoothstep(-aa, aa, edge)));
}
