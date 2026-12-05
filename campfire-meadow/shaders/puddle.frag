#version 430 core

layout(binding = 0) uniform sampler2D reflectionMap;
layout(binding = 7) uniform sampler2D rainImpacts;
layout(binding = 10) uniform sampler2D bedDepth;
uniform vec3 eye, rightAxis, upAxis, frontAxis;
uniform vec2 resolution, projection, clipRange;
uniform vec2 impactOrigin;
uniform float clockTime, rain, impactGrid;
in vec2 localPosition;
in vec3 worldPosition;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 ambientLight;
layout(location = 2) out vec4 directFireLight;

vec2 rainRipples(vec2 p, vec2 dx, vec2 dy) {
    if (rain <= .005) return vec2(0.0);
    ivec2 home = ivec2(floor(p * impactGrid) - impactOrigin);
    ivec2 size = textureSize(rainImpacts, 0);
    vec2 slope = vec2(0.0);
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 cell = home + ivec2(x, y);
            if (any(lessThan(cell, ivec2(0))) || any(greaterThanEqual(cell, size))) continue;
            vec4 impact = texelFetch(rainImpacts, cell, 0);
            if (impact.w < 2.0) continue;
            float age = (impact.w - 2.0) * 2.0;
            float variation = fract(dot(impact.xz, vec2(41.27, 38.56)));
            vec2 delta = p - impact.xz;
            float distance = length(delta);
            vec2 radial = delta / max(distance, .004);
            float front = distance - age * (.110 + .047 * variation);
            float waveNumber = mix(210.0, 320.0, variation);
            float footprint = abs(dot(radial, dx)) + abs(dot(radial, dy));
            float resolved = 1.0 - smoothstep(1.1, 3.141593, waveNumber * footprint);
            float envelope = smoothstep(-.044, -.018, front) *
                             (1.0 - smoothstep(.002, .011, front));
            float lifetime = smoothstep(.01, .08, age) * (1.0 - smoothstep(.37, .78, age));
            float strength = cos(front * waveNumber) * envelope * lifetime * resolved;
            slope += radial * (strength * mix(.64, 1.0, variation));
        }
    }
    return slope;
}

vec2 projectReflection(vec3 ray) {
    vec3 mirrorFront = frontAxis * vec3(1.0, -1.0, 1.0);
    vec3 mirrorUp = upAxis * vec3(1.0, -1.0, 1.0);
    vec2 plane = vec2(dot(ray, rightAxis), dot(ray, mirrorUp));
    return plane * projection * (.5 / max(dot(ray, mirrorFront), .12));
}

void main() {
    vec2 p = worldPosition.xz;
    vec2 dx = dFdx(p), dy = dFdy(p);
    vec3 toEye = eye - worldPosition;
    vec3 v = normalize(toEye);
    float depth = texelFetch(bedDepth, ivec2(gl_FragCoord.xy), 0).r;
    float bedZ = clipRange.x * clipRange.y / (clipRange.y - depth * (clipRange.y - clipRange.x));
    float waterZ = -dot(toEye, frontAxis);
    float waterDepth = max(0.0, bedZ - waterZ) * v.y / max(dot(-v, frontAxis), .12);
    float shoreline = smoothstep(.0005, .009, waterDepth);
    shoreline *= 1.0 - smoothstep(.97, 1.05, length(localPosition));
    if (shoreline < .004) discard;

    vec2 slope = rainRipples(p, dx, dy) * .13;
    vec2 breeze = vec2(6.3, 4.1);
    vec2 crosswave = vec2(10.2, -8.6);
    slope += breeze * (.00063 * sin(dot(p, breeze) - clockTime * 2.8));
    slope += crosswave * (.00029 * sin(dot(p, crosswave) - clockTime * 3.6));
    vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
    float cosTheta = clamp(dot(n, v), 0.0, 1.0);
    float fresnel = .021 + .979 * pow(1.0 - cosTheta, 5.0);
    // Snell's law keeps the path through this shallow layer finite at grazing angles.
    const float airToWater = 1.0 / 1.333;
    float cosRefracted = sqrt(1.0 - airToWater * airToWater * (1.0 - cosTheta * cosTheta));
    float transmittance = exp(-min(waterDepth, .16) * 8.1 / cosRefracted);
    float sediment = (1.0 - fresnel) * (1.0 - transmittance);
    float opacity = fresnel + sediment;
    float alpha = shoreline * opacity;
    if (alpha < .004) discard;

    vec3 flatRay = reflect(-v, vec3(0.0, 1.0, 0.0));
    vec3 rippleRay = reflect(-v, n);
    vec2 distortion = projectReflection(rippleRay) - projectReflection(flatRay);
    vec2 sampleUV = gl_FragCoord.xy / resolution +
                    clamp(distortion * .19, vec2(-.008), vec2(.008)) * smoothstep(0.0, .03, waterDepth);
    vec2 blur = vec2(1.4, .72) / resolution;
    vec3 reflection = (texture(reflectionMap, sampleUV).rgb * 2.0 +
                       texture(reflectionMap, sampleUV - blur).rgb + texture(reflectionMap, sampleUV + blur).rgb) * .25;
    vec3 silt = min(reflection, vec3(1.0)) * vec3(.105, .082, .055);
    vec3 water = (reflection * fresnel + silt * sediment) / max(opacity, .001);
    color = vec4(water, alpha);
    ambientLight = vec4(0.0, 0.0, 0.0, alpha);
    directFireLight = ambientLight;
}
