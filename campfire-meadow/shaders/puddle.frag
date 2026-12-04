#version 430 core

layout(binding = 0) uniform sampler2D reflectionMap;
uniform vec3 eye, rightAxis, upAxis;
uniform vec2 resolution;
uniform float clockTime, wetness, rain;
in vec2 localPosition;
in vec3 worldPosition;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 ambientLight;
layout(location = 2) out vec4 directFireLight;

vec3 hash(vec2 p) {
    vec3 q = fract(vec3(p.xyx) * vec3(.1031, .1030, .0973));
    q += dot(q, q.yxz + 33.33);
    return fract((q.xxy + q.yzz) * q.zyx);
}

vec2 rainRipples(vec2 p) {
    const float grid = 6.4;
    vec2 home = floor(p * grid);
    vec2 slope = vec2(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 cell = home + vec2(x, y);
            vec3 pattern = hash(cell);
            if (pattern.z > rain * .78) continue;
            float impact = clockTime * (.96 + .63 * pattern.x) + pattern.y;
            vec3 drop = hash(cell + floor(impact) * vec2(51.3, -73.7));
            vec2 delta = p - (cell + .12 + drop.xy * .76) / grid;
            float distance = length(delta);
            float age = fract(impact);
            float front = distance - age * (.092 + .050 * drop.z);
            float envelope = smoothstep(-.046, -.018, front) * (1.0 - smoothstep(.001, .012, front));
            float strength = sin(front * 278.0) * envelope * sin(age * 3.141593);
            slope += delta * (strength / max(distance, .004));
        }
    }
    return slope;
}

void main() {
    vec2 p = worldPosition.xz;
    float radius = length(localPosition) + .040 * sin(dot(p, vec2(9.9, -15.6)))
                                        + .021 * sin(dot(p, vec2(17.6, 28.2)));
    float edge = mix(.29, .96, smoothstep(.26, .91, wetness));
    float coverage = 1.0 - smoothstep(edge - .08, edge, radius);
    if (coverage < .004) discard;

    vec2 slope = rainRipples(p) * .10;
    slope += vec2(sin(p.x * 33.0 - p.y * 27.0 + clockTime * 4.0),
                  sin(p.y * 39.0 + p.x * 29.0 - clockTime * 3.4)) * .014;
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    vec3 v = normalize(eye - worldPosition);
    float cosTheta = clamp(dot(n, v), 0.0, 1.0);
    float fresnel = .021 + .979 * pow(1.0 - cosTheta, 5.0);
    float depth = .062 * max(0.0, 1.0 - radius * radius);
    float sediment = 1.0 - exp(-depth * 7.7 / max(cosTheta, .23));
    float opacity = fresnel + (1.0 - fresnel) * sediment;
    float alpha = coverage * opacity * smoothstep(.26, .60, wetness);
    if (alpha < .004) discard;

    vec3 rippleNormal = vec3(-slope.x, 0.0, -slope.y);
    vec2 distortion = vec2(dot(rippleNormal, rightAxis), dot(rippleNormal, upAxis));
    vec2 sampleUV = gl_FragCoord.xy / resolution + clamp(distortion, vec2(-.30), vec2(.30)) * .028;
    vec2 blur = vec2(1.4, .72) / resolution;
    vec3 reflection = (texture(reflectionMap, sampleUV).rgb * 2.0 +
                       texture(reflectionMap, sampleUV - blur).rgb + texture(reflectionMap, sampleUV + blur).rgb) * .25;
    vec3 water = reflection * fresnel / max(opacity, .001);
    color = vec4(water, alpha);
    ambientLight = vec4(0.0, 0.0, 0.0, alpha);
    directFireLight = ambientLight;
}
