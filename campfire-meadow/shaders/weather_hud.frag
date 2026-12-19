#version 430 core
layout(binding = 0) uniform sampler2D labels;

uniform vec2 resolution, windowSize, panelOrigin, panelSize, buttonOrigin, buttonSize;
uniform vec3 values;
uniform vec2 fire; // requested position and weather-adjusted fill
uniform float panelScale;
uniform int focus, preset, hoveredPreset;
out vec4 color;

float roundRect(vec2 p, vec2 halfSize, float radius) {
    vec2 q = abs(p) - halfSize + radius;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - radius;
}

void main() {
    vec2 screen = gl_FragCoord.xy / resolution;
    vec2 p = (vec2(screen.x, 1.0 - screen.y) * windowSize - panelOrigin) / panelScale;
    float aa = .8 / panelScale;
    float edge = roundRect(p - panelSize * .5, panelSize * .5, 12.0);
    if (edge > aa) discard;
    vec3 rgb = mix(vec3(.061, .082, .095), vec3(.19, .25, .27), smoothstep(-2.1, 0.0, edge));
    float divider = min(min(abs(p.y - 79.5), abs(p.y - 153.5)), min(abs(p.y - 227.5), abs(p.y - 307.0)));
    rgb = mix(rgb, vec3(.24, .31, .31), 1.0 - smoothstep(.35, 1.3, divider));

    vec4 positions = vec4(values, fire.x);
    for (int i = 0; i < 4; ++i) {
        float y = 47.0 + 74.0 * float(i);
        float end = mix(20.0, 280.0, positions[i]);
        float level = i == 3 ? mix(20.0, 280.0, fire.y) : end;
        vec3 accent = i == 0 ? vec3(.98, .69, .37) : i == 1 ? vec3(.53, .84, .87) :
                      i == 2 ? vec3(.69, .84, .50) : vec3(1., .45, .22);
        float track = length(vec2(p.x - clamp(p.x, 20.0, 280.0), p.y - y));
        float fill = length(vec2(p.x - clamp(p.x, 20.0, level), p.y - y));
        rgb = mix(rgb, vec3(.24, .32, .35), 1.0 - smoothstep(2.45, 2.45 + aa, track));
        if (i == 3 && level < end) {
            float requested = length(vec2(p.x - clamp(p.x, 20.0, end), p.y - y));
            rgb = mix(rgb, accent * .47, 1.0 - smoothstep(2.45, 2.45 + aa, requested));
        }
        if (i != 3 || fire.y > 0.0)
            rgb = mix(rgb, accent, 1.0 - smoothstep(2.45, 2.45 + aa, fill));
        float middle = length(vec2(abs(p.x - 150.0) - (i == 2 ? 260.0 / 6.0 : 0.0), p.y - y));
        rgb = mix(rgb, vec3(.56, .65, .66), 1.0 - smoothstep(2.7, 2.7 + aa, middle));
        float knob = length(p - vec2(end, y));
        if (focus == i)
            rgb = mix(rgb, accent * .52, 1.0 - smoothstep(10.0, 10.0 + aa, knob));
        rgb = mix(rgb, accent, 1.0 - smoothstep(6.8, 6.8 + aa, knob));
        rgb = mix(rgb, vec3(.96, .97, .94), 1.0 - smoothstep(4.4, 4.4 + aa, knob));
    }
    bool heading = p.y < 36.0 || (p.y >= 83.0 && p.y < 110.0) ||
                   (p.y >= 157.0 && p.y < 184.0) || (p.y >= 231.0 && p.y < 258.0 && p.x < 98.0) ||
                   (p.y > 307.0 && p.x < 120.0);
    vec3 ink = heading ? vec3(.96, .96, .93) : vec3(.64, .73, .74);
    if (p.y >= buttonOrigin.y - 3.0) {
        vec2 local = p - buttonOrigin;
        int index = clamp(int(floor(local.x / buttonSize.x)), 0, 3);
        vec2 center = buttonSize * vec2(float(index) + .5, .5);
        float d = roundRect(local - center, buttonSize * .5 - vec2(2.0, 0.0), 6.0);
        bool selected = index == preset;
        vec3 fill = index == hoveredPreset ? vec3(.25, .33, .34) : vec3(.145, .195, .205);
        if (selected && focus == 4)
            rgb = mix(rgb, vec3(1.0, .90, .72), 1.0 - smoothstep(1.0, 1.0 + aa, d));
        if (selected) fill = vec3(1.0, .74, .44);
        rgb = mix(rgb, fill, 1.0 - smoothstep(-aa, aa, d));
        ink = selected ? vec3(.08, .11, .12) : vec3(.88, .93, .92);
    }
    rgb = mix(rgb, ink, texture(labels, p / panelSize).r);
    color = vec4(rgb, .94 * (1.0 - smoothstep(-aa, aa, edge)));
}
