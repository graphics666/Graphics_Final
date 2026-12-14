#version 430 core
in vec3 worldPos,worldNormal;
in vec2 texcoord;
flat in int material;
in float tint;

layout(binding=0) uniform sampler3D noiseAtlas;
layout(binding=1) uniform sampler2D moonShadowNear;
layout(binding=2) uniform sampler2D moonShadowFar;
layout(binding=3) uniform sampler2DArray branchMap;
layout(binding=4) uniform sampler2D pitColor;
layout(binding=5) uniform sampler2DArray floorMap;
layout(binding=6) uniform sampler2D barkMap;
layout(binding=7) uniform sampler2D alpineMap;
layout(binding=8) uniform samplerCube fireShadow;
layout(binding=9) uniform sampler2DArray mossRockMaps;
layout(binding=10) uniform sampler2DArray skyLighting;
layout(binding=11) uniform sampler2D pitNormal;
layout(binding=12) uniform sampler2DArray cliffMaterials;
layout(binding=13) uniform sampler2D cliffNormal;
layout(binding=14) uniform sampler2DArray floorNormal;
layout(binding=15) uniform sampler2D fireLights;

uniform vec3 eye,moonDirection;
uniform float clockTime;
uniform vec3 skyWeights, skyAngles, directLight, shadowDirection;
uniform vec3 duskSky, stormTint, sunDirection;
uniform vec3 cloudShadow;
uniform vec2 skyWeather;
uniform float hearthGlow, surfaceWetness, meadowCoverSpan, mountainMapSpan;
uniform bool prefilteredSky, mappedMountain;
layout(location=0) out vec4 color;
layout(location=1) out vec4 ambientLight;
layout(location=2) out vec4 directFireLight;

const vec3 firePos  = vec3(0.0, 1.16, 0.0);
const vec3 emberPos = vec3(0.0, 0.34, 0.0);
const float PI = 3.14159265;

vec3 sampleSkyLighting(vec3 direction, bool specular, float roughness) {
    float azimuth = atan(direction.z, direction.x) / (2.0 * PI) + .5;
    float elevation = acos(clamp(direction.y, -1.0, 1.0)) / PI;
    float level = prefilteredSky ? (specular ? roughness * 5.0 : 1.0) : 0.0;
    float firstLayer = specular && prefilteredSky ? 5.0 : 0.0;
    vec3 clear = vec3(0.0);
    if (skyWeather.x < 1.0) {
        for (int i = 0; i < 3; ++i) {
            if (skyWeights[i] > .001) {
                vec3 coord = vec3(azimuth + skyAngles[i] / (2.0 * PI), elevation, firstLayer + float(i));
                vec3 layer = textureLod(skyLighting, coord, level).rgb;
                // In clear sun the open sky is a cool fill. Keep ground-facing
                // bounce weaker than the zenith, especially under tree crowns.
                if (i == 0) layer *= vec3(.51, .64, .83) * mix(.68, 1.0, smoothstep(-.5, .8, direction.y));
                if (i == 2) layer *= vec3(1.25, 1.62, 2.40);
                if (i == 1) {
                    layer *= mix(vec3(1.31, .87, .66), vec3(.92, .94, 1.0), smoothstep(.12, .86, direction.y));
                    if (duskSky.x > .001) {
                        vec3 dusk = textureLod(skyLighting, vec3(azimuth + duskSky.y / (2.0 * PI),
                                                               elevation, firstLayer + 4.0), level).rgb;
                        layer = mix(layer, dusk, duskSky.x);
                    }
                }
                clear += layer * skyWeights[i];
            }
        }
    }
    if (skyWeather.x <= 0.0) return clear;
    vec3 storm = textureLod(skyLighting, vec3(azimuth, elevation, firstLayer + 3.0), level).rgb;
    return mix(clear, storm * stormTint * (1.0 - .26 * skyWeather.y), skyWeather.x);
}

vec3 skyIrradiance(vec3 direction) { return sampleSkyLighting(direction, false, 1.0); }

// Karis' mobile fit to the integrated Smith GGX environment BRDF.
float environmentReflectance(float f0, float roughness, float cosView) {
    vec4 fit = roughness * vec4(-1.0, -.0275, -.572, .022) + vec4(1.0, .0425, 1.04, -.04);
    float grazing = min(fit.x * fit.x, exp2(-9.28 * max(cosView, 0.0))) * fit.x + fit.y;
    vec2 scaleBias = vec2(-1.04, 1.04) * grazing + fit.zw;
    return clamp(f0 * scaleBias.x + scaleBias.y, 0.0, 1.0);
}

float flicker(float t) {
    return .96 + .062 * sin(7.9 * t) + .044 * sin(13.1 * t + 1.4) + .026 * sin(22.3 * t + .5);
}

// Dual-scale rotated UV sampling eliminates visible tiling on forest floor & cliffs
vec3 sampleNoTile(sampler2D tex, vec2 uv, float scale2) {
    vec2 uv2 = mat2(.80, -.60, .60, .80) * (uv * scale2) + vec2(.37, .71);
    float blend = smoothstep(.22, .78, texture(noiseAtlas, vec3(uv * .16, .25)).g);
    return mix(texture(tex, uv).rgb, texture(tex, uv2).rgb, blend * .48);
}

vec3 cliffAlbedo(vec3 p, vec3 weights) {
    return texture(cliffMaterials, vec3(p.yz, 0.0)).rgb * weights.x +
           texture(cliffMaterials, vec3(p.xz, 0.0)).rgb * weights.y +
           texture(cliffMaterials, vec3(p.xy, 0.0)).rgb * weights.z;
}

float shadowDistance(vec3 direction) {
    float d = texture(fireShadow, direction).r;
    float major = max(abs(direction.x), max(abs(direction.y), abs(direction.z)));
    float z = .09 * 24.0 / (24.0 - d * (24.0 - .09));
    return z * length(direction) / max(major, .0001);
}

// Blocker distance determines the penumbra; all comparisons use metres.
float shadowAt(vec3 p, vec3 n) {
    vec3 delta = p - firePos;
    float dist = length(delta);
    if (dist > 23.0 || dist < .10) return 1.0;
    vec3 dir = normalize(delta + n * (.006 + .001 * dist));
    vec3 tangent = normalize(cross(dir, abs(dir.y) < .95 ? vec3(0,1,0) : vec3(1,0,0)));
    vec3 bitangent = cross(dir, tangent);
    float bias = .009 + .016 * (1.0 - abs(dot(n, -dir)));
    float rot = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(.06711056, .00583715)))) * 6.283185;
    float blocker = 0.0, count = 0.0;
    for (int i = 0; i < 6; ++i) {
        float a = float(i) * 2.3999632 + rot;
        vec3 off = (tangent * cos(a) + bitangent * sin(a)) * (.14 / max(dist, .4)) * sqrt((float(i) + .5) / 6.0);
        float z = shadowDistance(dir + off);
        if (z < dist - bias) { blocker += z; count += 1.0; }
    }
    if (count < .5) return 1.0;
    blocker /= count;
    float penumbra = clamp(.18 * (dist - blocker) / max(blocker * dist, .05), .0011, .045);
    float s = 0.0;
    for (int i = 0; i < 16; ++i) {
        float a = float(i) * 2.3999632 + rot;
        vec3 off = (tangent * cos(a) + bitangent * sin(a)) * sqrt((float(i) + .5) / 16.0) * penumbra;
        s += step(dist - bias, shadowDistance(dir + off));
    }
    return s / 16.0;
}

// Smooth compact weights for two adjacent shadow texels. Both the weight
// and its slope reach zero when a tap leaves the four-texel footprint.
vec2 shadowWeights(float offset) {
    vec2 d = vec2(offset, offset + 1.0) * .5;
    vec2 w = max(1.0 - d * d, vec2(0.0));
    return w * w;
}

float moonCascade(sampler2D map, vec3 p, vec3 n, float extent, float normalBias) {
    vec3 forward = -shadowDirection;
    vec3 right = normalize(cross(forward, vec3(0,1,0)));
    vec3 up = cross(right, forward);
    vec3 q = p + n * normalBias;
    vec2 uv = vec2(dot(q, right), dot(q, up)) / (2.0 * extent) + .5;
    if (any(lessThan(uv, vec2(.001))) || any(greaterThan(uv, vec2(.999)))) return 1.0;
    // Receiver bias must grow on grazing terrain. A fixed six-millimetre bias
    // is enough for a horizontal receiver but leaves quantised self-shadow
    // bands on the broad sloping terrain triangles.
    float ndl = abs(dot(normalize(n), forward));
    float slope = clamp((1.0 - ndl) / max(ndl, .16), 0.0, 4.0);
    float bias = (.000035 + .00018 * slope) * (extent < 60.0 ? 1.25 : 1.0);
    float ref = (200.0 - dot(q, shadowDirection) - .1) / 419.9 - bias;
    vec2 size = vec2(textureSize(map, 0));
    vec2 pixel = uv * size - .5;
    vec2 center = floor(pixel) + 1.0;
    vec2 f = fract(pixel);
    float visibility = 0.0, weight = 0.0;
    float softness = .000018 + bias * .16;
    // Compare before filtering. The gather order is (0,1), (1,1), (1,0), (0,0).
    // Weights follow the exact receiver position, even between shadow texels.
    for (int y = -1; y <= 1; y += 2) {
        vec2 wy = shadowWeights(float(y) - f.y);
        for (int x = -1; x <= 1; x += 2) {
            vec2 wx = shadowWeights(float(x) - f.x);
            vec4 w = wx.xyyx * wy.yyxx;
            vec4 depth = textureGather(map, (center + vec2(x, y)) / size);
            visibility += dot(w, smoothstep(ref - softness, ref + softness, depth));
            weight += dot(w, vec4(1.0));
        }
    }
    return visibility / weight;
}

float moonVisibility(vec3 p, vec3 n) {
    vec3 right = normalize(cross(-shadowDirection, vec3(0,1,0)));
    vec3 up = cross(right, -shadowDirection);
    float edge = max(abs(dot(p, right)), abs(dot(p, up))) / 44.0;
    float near = edge < .98 ? moonCascade(moonShadowNear, p, n, 44.0, .025) : 1.0;
    float visibility = near;
    if (edge >= .82)
        visibility = mix(near, moonCascade(moonShadowFar, p, n, 185.0, .12), smoothstep(.82, .98, edge));
    if (cloudShadow.z > .001 && p.y < cloudShadow.y) {
        vec2 point = p.xz + (cloudShadow.y - p.y) * moonDirection.xz / max(.14, moonDirection.y);
        vec2 uv = clamp(.5 + point * cloudShadow.x, 0.0, 1.0);
        visibility *= 1.0 - cloudShadow.z * textureLod(skyLighting, vec3(uv, 10.0), 0.0).r;
    }
    return visibility;
}

vec3 perturb(vec3 n, vec2 uv, vec3 detail, float strength) {
    vec3 p1 = dFdx(worldPos), p2 = dFdy(worldPos);
    vec2 u1 = dFdx(uv), u2 = dFdy(uv);
    vec3 a = cross(p2, n), b = cross(n, p1);
    vec3 tangent = a * u1.x + b * u2.x;
    vec3 bitangent = a * u1.y + b * u2.y;
    float inv = inversesqrt(max(1e-12, max(dot(tangent, tangent), dot(bitangent, bitangent))));
    return normalize(n * max(detail.z, .3) + strength * inv * (tangent * detail.x + bitangent * detail.y));
}

vec3 triplanarNormal(sampler2D map, vec3 p, vec3 n, vec3 weights, float strength) {
    vec3 x = perturb(n, p.yz, texture(map, p.yz).rgb * 2.0 - 1.0, strength);
    vec3 y = perturb(n, p.xz, texture(map, p.xz).rgb * 2.0 - 1.0, strength);
    vec3 z = perturb(n, p.xy, texture(map, p.xy).rgb * 2.0 - 1.0, strength);
    return normalize(x * weights.x + y * weights.y + z * weights.z);
}

vec3 heightNormal(vec3 n, float height, float strength) {
    vec3 dx = dFdx(worldPos), dy = dFdy(worldPos);
    vec3 a = cross(dy, n), b = cross(n, dx);
    float det = dot(dx, a);
    vec3 gradient = sign(det) * (dFdx(height) * a + dFdy(height) * b);
    return normalize(max(abs(det), 1e-9) * n - strength * gradient);
}

vec2 hash2(vec2 p) {
    return fract(sin(vec2(dot(p, vec2(127.1,311.7)), dot(p, vec2(269.5,183.3)))) * 43758.5453);
}

// Charcoal checks follow cell boundaries rather than repeating bright bark stripes.
float charFissure(vec2 uv) {
    vec2 cell = floor(uv), f = fract(uv);
    float first = 8.0, second = 8.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 offset = vec2(x,y);
            vec2 d = offset + .18 + .64 * hash2(cell + offset) - f;
            float d2 = dot(d,d);
            if (d2 < first) { second = first; first = d2; }
            else second = min(second, d2);
        }
    }
    float edge = second - first;
    float aa = max(fwidth(edge), .008);
    return 1.0 - smoothstep(.022 - aa, .052 + aa, edge);
}

// GGX Microfacet specular BRDF
float ggxSpec(vec3 n, vec3 v, vec3 l, float rough, float f0) {
    vec3 h = normalize(v + l);
    float ndh = max(dot(n, h), 0.0);
    float ndv = max(dot(n, v), .001);
    float ndl = max(dot(n, l), 0.0);
    float vdh = max(dot(v, h), 0.0);
    float a = rough * rough;
    float a2 = a * a;
    float denom = ndh * ndh * (a2 - 1.0) + 1.0;
    float D = a2 / (PI * denom * denom + 1e-5);
    float k = (rough + 1.0) * (rough + 1.0) * .125;
    float G = (ndv / (ndv * (1.0 - k) + k)) * (ndl / (ndl * (1.0 - k) + k));
    float F = f0 + (1.0 - f0) * pow(1.0 - vdh, 5.0);
    return (D * G * F) / (4.0 * ndv * ndl + 1e-4) * ndl;
}

vec3 diffuseBRDF(vec3 base, vec3 n, vec3 v, vec3 l, float rough, float f0) {
    float ndl = max(dot(n, l), 0.0), ndv = max(dot(n, v), 0.0);
    float ldh = max(dot(l, normalize(l + v)), 0.0);
    float grazing = .5 + 2.0 * rough * ldh * ldh;
    float lightScatter = 1.0 + (grazing - 1.0) * pow(1.0 - ndl, 5.0);
    float viewScatter = 1.0 + (grazing - 1.0) * pow(1.0 - ndv, 5.0);
    return base * ((1.0 - f0) / PI) * lightScatter * viewScatter * ndl;
}

void main() {
    vec3 p = worldPos;
    vec3 n = normalize(worldNormal);
    vec3 geometricNormal = n;
    vec3 toEye = eye - p;
    vec3 v = normalize(toEye);
    bool meadowPlant = material == 1 || material == 8 || material == 27 || (material >= 15 && material <= 17);
    bool foliage = meadowPlant || material == 2 || material == 14 || material == 18 || material == 21 || material == 26;
    if (foliage && dot(n, v) < 0.0) n = -n;
    float radius = length(p.xz);

    vec3 base = vec3(.14);
    vec3 emission = vec3(0.0);
    float sss = 0.0;
    float rough = .78;
    float f0 = .035;
    float ao = 1.0;
    float coverage = 1.0;
    float daylight = 1.0 - skyWeights.z;
    float roots = 0.0, groundPorosity = 0.0;

    if (material == 0) {
        ao *= (1.0 - min(.72, 1.85 * texcoord.x)) * (1.0 - .78 * texcoord.y);
        float mountain = smoothstep(38.0, 56.0, radius);
        float tundra = (1.0 - smoothstep(20.0, 40.0, p.y)) * smoothstep(.39, .89, geometricNormal.y);
        vec3 meadowCol = vec3(0.0);
        float damp = 0.0;
        if (mountain < 1.0 || (tundra > 0.0 && daylight > 0.0)) {
            damp = smoothstep(.29, .69, texture(noiseAtlas, vec3(p.xz * .083 + .18, .37)).g);
            meadowCol = sampleNoTile(alpineMap, p.xz * .22 + vec2(.31, .66), .61);
            meadowCol *= mix(vec3(1.0), mix(vec3(.99, 1.02, .66), vec3(.48, .82, .39), damp), daylight);
        }
        if (mountain < 1.0) {
            // Near the fire, separate the bare soil from the modeled leaf litter.
            float soilVariation = texture(noiseAtlas, vec3(p.xz * .30 + .18, .37)).g;
            float sand = 1.0 - smoothstep(4.7, 8.7, radius + 3.1 * (soilVariation - .5));
            vec2 uv1 = p.xz * .40;
            vec2 uv2 = mat2(.80, -.60, .60, .80) * (uv1 * .57) + vec2(.37, .71);
            float floorBlend = smoothstep(.22, .78, texture(noiseAtlas, vec3(uv1 * .16, .25)).g) * .48;
            vec3 floorCol = vec3(0.0);
            if (sand < 1.0)
                floorCol = (1.0 - sand) * mix(texture(floorMap, vec3(uv1, 0.0)).rgb,
                                             texture(floorMap, vec3(uv2, 0.0)).rgb, floorBlend);
            if (sand > 0.0)
                floorCol += sand * mix(texture(floorMap, vec3(uv1 * 1.25, 1.0)).rgb,
                                       texture(floorMap, vec3(uv2 * 1.25, 1.0)).rgb, floorBlend) * 1.24;
            float earthMask = .22;
            float coverBlend = 1.0 - smoothstep(31.0, 38.0, radius);
            if (coverBlend > 0.0) {
                roots = texture(alpineMap, .5 + p.xz / meadowCoverSpan).a;
                float sward = smoothstep(.10, .59, roots + (soilVariation - .5) * .35);
                earthMask = mix(earthMask, mix(.86, .09, sward), coverBlend);
                meadowCol *= mix(vec3(1.0), vec3(.57, .81, .47), roots * daylight * coverBlend);
                ao *= 1.0 - .39 * roots * coverBlend;
            }
            earthMask = clamp(earthMask * mix(1.0, mix(.83, 1.14, 1.0 - damp), daylight), 0.0, 1.0);
            base = mix(meadowCol * vec3(.86, .98, .74), floorCol * vec3(.96, .88, .78), earthMask);
            // Fallen needles replace the sun-loving meadow under dense crowns.
            base = mix(base, floorCol * vec3(.60, .51, .40), texcoord.y * .83);
            // Ash spreads between the stones and thins into the surrounding soil.
            float ashEdge = radius + .74 * (soilVariation - .5);
            float scorch = smoothstep(.88, 1.94, ashEdge);
            base *= mix(vec3(.18, .19, .21), vec3(.86, .83, .77), scorch);
            base *= mix(.74, 1.07, smoothstep(.19, .77, soilVariation));
            float collar = (radius - 1.08) / .17;
            float pitContact = 1.0 - .43 * exp(-collar * collar);
            ao *= pitContact;
            groundPorosity = mix(.48, .89, earthMask) * (.81 + .19 * soilVariation);
            rough = clamp(.80 + .12 * earthMask - .15 * smoothstep(.05, .36, floorCol.g), .66, .96);

            float normalDetail = (1.0 - smoothstep(36.0, 48.0, radius)) *
                                 (1.0 - smoothstep(784.0, 2304.0, dot(toEye, toEye)));
            if (normalDetail > 0.0) {
                vec3 detail1 = vec3(0.0), detail2 = vec3(0.0);
                if (sand < 1.0) {
                    detail1 = (1.0 - sand) * texture(floorNormal, vec3(uv1, 0.0)).rgb;
                    detail2 = (1.0 - sand) * texture(floorNormal, vec3(uv2, 0.0)).rgb;
                }
                if (sand > 0.0) {
                    detail1 += sand * texture(floorNormal, vec3(uv1 * 1.25, 1.0)).rgb;
                    detail2 += sand * texture(floorNormal, vec3(uv2 * 1.25, 1.0)).rgb;
                }
                float strength = normalDetail * mix(.41, .96, earthMask);
                vec3 n1 = perturb(n, uv1, detail1 * 2.0 - 1.0, strength);
                vec3 n2 = perturb(n, uv2, detail2 * 2.0 - 1.0, strength);
                n = normalize(mix(n1, n2, floorBlend));
            }
        }
        if (mountain > 0.0) {
            vec3 weights = pow(abs(geometricNormal), vec3(3.0));
            weights /= max(.001, dot(weights, vec3(1.0)));
            vec3 q = p * .085;
            vec3 q2 = p * .032 + vec3(.41, .17, .63);
            vec3 rock = mix(cliffAlbedo(q, weights), cliffAlbedo(q2, weights), .45);
            float strata = texture(cliffMaterials, vec3(p.xz * .044 + vec2(.12, .38), 0.0)).g;
            float microRidge = texture(noiseAtlas, p * .045).g;
            float survey = mappedMountain ? smoothstep(.07, .96, tint) : 0.0;
            vec4 surface = vec4(0.0);
            if (survey > 0.0) surface = texture(cliffMaterials, vec3(.5 + p.xz / mountainMapSpan, 1.0));
            float exposedSlope = 1.0 - smoothstep(.52, .92, geometricNormal.y);
            float detailStrength = mix(.68, mix(.55, 1.16, exposedSlope) * (1.0 - .70 * surface.a), survey);
            vec3 rockNormal = triplanarNormal(cliffNormal, q, geometricNormal, weights, detailStrength);
            n = normalize(mix(n, rockNormal, mountain));

            // Realistic Alpine snowline: settles on gentler ledges & upper couloirs, bare granite on steep crags
            float snowHeight = p.y + 4.2 * sin(p.x * .13 + p.z * .08) + 9.5 * strata + 4.5 * (microRidge - .5);
            float snow = smoothstep(53.0, 68.0, snowHeight) * smoothstep(.28, .69, geometricNormal.y + .18 * strata);
            vec3 granite = vec3(.036, .044, .056) + rock * .76 * (.72 + .55 * microRidge);
            float snowSun = max(dot(geometricNormal, sunDirection), 0.0);
            float sunsetWarmth = skyWeights.y * (1.0 - duskSky.x) *
                                  (1.0 - .72 * skyWeather.y) * smoothstep(.08, .72, snowSun) *
                                  smoothstep(-.008, .035, sunDirection.y);
            vec3 snowCol = mix(vec3(.66, .76, .92), vec3(1.03, .82, .67), sunsetWarmth)
                          * (.84 + .32 * strata);
            vec3 exposed = mix(granite, mix(granite * vec3(1.20, 1.06, .91), meadowCol * vec3(.76, .93, .69), tundra), daylight);
            vec3 alpineCol = mix(exposed, snowCol, snow);
            if (survey > 0.0) {
                float grains = dot(rock, vec3(.2126, .7152, .0722));
                float exposedRock = (1.0 - surface.a) * exposedSlope;
                float relief = mix(.64, 1.32, smoothstep(.055, .34, grains));
                // Separate high-albedo snow in the survey from weathered rock.
                // Fractures and deep gullies retain darker stone and talus.
                float snowCover = smoothstep(.33, .57, surface.b);
                vec3 graniteTint = mix(vec3(.48, .54, .62), vec3(.86, .83, .77), microRidge);
                vec3 weathered = surface.rgb * mix(graniteTint, vec3(.44, .60, .45), surface.a);
                weathered *= mix(1.0, relief, .42 + .58 * exposedRock) * (1.0 - min(.46, texcoord.x * 1.34));
                vec3 surveyColor = mix(weathered, snowCol, snowCover);
                alpineCol = mix(alpineCol, surveyColor, survey);
                snow = mix(snow, snowCover, survey);
            }
            base = mix(base, alpineCol, mountain);
            rough = mix(rough, mix(.82, .36, snow), mountain);
            f0 = mix(f0, mix(.035, .06, snow), mountain);
        }
    } else if (material == 28) {
        vec2 leaf = texcoord;
        float margin = abs(leaf.x - .5) * 2.0;
        float veins = leaf.y * 6.8 - margin * 1.25;
        float twigs = 1.0 - smoothstep(.032, .092 + fwidth(veins), abs(fract(veins) - .5));
        float rib = 1.0 - smoothstep(.013, .036 + fwidth(margin), margin);
        vec2 sampleUV = (vec2(480.0, 1333.0) + vec2(15.0, 19.0) * leaf) / 2048.0;
        vec3 flecks = texture(floorMap, vec3(sampleUV, 0.0)).rgb;
        float pigment = smoothstep(.026, .38, dot(flecks, vec3(.2126, .7152, .0722)));
        vec3 orange = mix(vec3(.084, .024, .006), vec3(.38, .107, .018), smoothstep(.08, .56, tint));
        base = mix(orange, vec3(.48, .33, .046), smoothstep(.48, .94, tint));
        base *= (.53 + .54 * pigment + .13 * rib + .07 * twigs) * (1.0 - .24 * pow(margin, 3.0));
        rough = mix(.84, .69, pigment);
        sss = .16;
    } else if (material == 1 || material == 8 || material == 15) {
        vec3 deepGreen = vec3(.042, .096, .032);
        vec3 olive     = vec3(.110, .180, .042);
        vec3 dryStraw  = vec3(.33, .246, .108);
        float growth = smoothstep(.31, .70, texture(noiseAtlas, vec3(p.xz * .12, .43)).g);
        deepGreen *= mix(vec3(.96, .94, 1.13), vec3(.88, 1.19, .80), growth);
        olive *= mix(vec3(1.18, .91, .77), vec3(.85, 1.15, .82), growth);
        vec3 living = mix(deepGreen, olive, smoothstep(.05, .75, tint));
        base = mix(living, dryStraw, smoothstep(.69, .99, tint));
        if (material == 8) base = mix(vec3(.24, .255, .10), vec3(.54, .38, .12), tint);
        if (material == 15) base = mix(vec3(.097, .137, .080), vec3(.163, .208, .121), tint);
        float h = clamp(texcoord.y, 0.0, 1.0);
        // Thin blades become nearly black at grazing view angles when their
        // root AO and low sunset irradiance are multiplied together. Keep a
        // small green floor and let the silhouette remain darker than the
        // surrounding meadow without turning into ink-like lines.
        ao = mix(.48, 1.0, pow(h, .56));
        base *= mix(.72, 1.08, h);
        float midrib = (texcoord.x - .5) * (material == 15 ? 23.0 : 14.0);
        float rib = exp(-midrib * midrib);
        float lengthFiber = sin(texcoord.x * 43.0 + .7 * sin(6.0 * h));
        base *= .92 + .08 * rib + .036 * lengthFiber;
        vec3 bladeSide = cross(n, vec3(0,1,0));
        bladeSide *= inversesqrt(max(dot(bladeSide, bladeSide), .001));
        if (material == 15) {
            float width = abs(texcoord.x - .5);
            float veinPhase = h * 110.0 - width * 29.0 + sin(h * 21.0) * .66;
            float veins = smoothstep(.87, 1.0, cos(veinPhase)) * (1.0 - smoothstep(1.0, 3.14, fwidth(veinPhase)));
            float velvet = pow(1.0 - abs(dot(n, v)), 2.6);
            base += vec3(.020, .021, .016) * (velvet * .8 + veins * .45);
        } else {
            n = normalize(n + bladeSide * ((texcoord.x - .5) * .22));
        }
        rough = mix(.89, .63, h);
        f0 = .025;
        sss = .46 * h;
    } else if (material == 16) {
        float t = clamp(texcoord.y - 1.0, 0.0, 1.0);
        float stripe = texcoord.x * 58.0 + .42 * sin(9.0 * t + tint * 3.8);
        float ribs = cos(stripe) * (1.0 - smoothstep(1.0, 3.14, fwidth(stripe)));
        vec3 tip = mix(vec3(.66, .347, .016), vec3(.94, .625, .061), tint);
        base = mix(tip * vec3(.87, .66, .59), tip, smoothstep(.05, .58, t)) * (1.0 + .052 * ribs);
        f0 = .026;
        rough = .72 - .11 * t;
        sss = .62;
    } else if (material == 17) {
        base = mix(vec3(.188, .052, .008), vec3(.79, .368, .045), tint);
        f0 = .027;
        rough = .77;
        sss = .16;
    } else if (material == 27) {
        base = mix(vec3(.073, .107, .037), vec3(.144, .175, .079), tint);
        f0 = .026;
        rough = .81;
        sss = .19;
    } else if (material == 2) {
        vec4 twig = texture(branchMap, vec3(texcoord, 0.0));
        if (twig.a < .26) discard;
        coverage = clamp((twig.a - .26) / max(fwidth(twig.a), .025) + .5, 0.0, 1.0);
        base = vec3(.018, .042, .034) + twig.rgb * (.62 + .46 * tint);
        vec3 green = vec3(.010, .025, .009) + twig.rgb * mix(vec3(.67, .91, .55), vec3(.89, 1.15, .74), tint);
        base = mix(base, green * vec3(.83, .90, .86), daylight);
        // Inner bough darkening toward trunk
        ao = mix(.38, 1.0, clamp(texcoord.y, 0.0, 1.0));
        rough = .68;
        sss = .14;
    } else if (material >= 19 && material <= 24) {
        float layer = float(material - 16);
        vec2 uv = fract(texcoord);
        vec2 dx = dFdx(texcoord), dy = dFdy(texcoord);
        vec4 photo = textureGrad(branchMap, vec3(uv, layer), dx, dy);
        vec4 surface = textureGrad(branchMap, vec3(uv, layer + 6.0), dx, dy);
        if (material == 21) {
            if (photo.a < .26) discard;
            coverage = clamp((photo.a - .26) / max(fwidth(photo.a), .025) + .5, 0.0, 1.0);
            base = photo.rgb * vec3(.79, .99, .78);
            f0 = .025;
            sss = .22;
            ao = tint;
        } else {
            base = photo.rgb * .90;
            f0 = .040;
            n = perturb(n, texcoord, surface.rgb * 2.0 - 1.0, .72);
        }
        rough = clamp(surface.a, .37, .93);
    } else if (material == 18) {
        base = mix(vec3(.032, .061, .032), vec3(.078, .105, .051), tint);
        ao = mix(.69, .98, texcoord.y);
        rough = .82;
        f0 = .026;
        sss = .16;
    } else if (material == 13 || material == 14) {
        vec3 surface = texture(branchMap, vec3(fract(texcoord), float(material - 12))).rgb;
        bool foliage = material == 14;
        base = surface * (foliage ? vec3(.91, 1.02, .77) : vec3(.87));
        rough = foliage ? .69 : .84;
        f0 = foliage ? .027 : .037;
        sss = foliage ? .19 : .0;
    } else if (material == 26) {
        vec3 inner = vec3(.084, .119, .085);
        vec3 silver = vec3(.237, .303, .230);
        base = mix(inner, silver, smoothstep(.18, .86, tint));
        float rib = exp(-abs(texcoord.x - .5) * 18.0);
        base *= .93 + .11 * rib + .08 * texcoord.y;
        ao = mix(.71, .99, tint);
        rough = .88;
        f0 = .032;
        sss = .22;
    } else if (material == 25) {
        base = mix(vec3(.092, .063, .041), vec3(.198, .153, .106), tint);
        rough = .91;
    } else if (material == 3 || material == 5) {
        vec2 buv = vec2(texcoord.x * 2.4 + tint, texcoord.y * .95);
        vec3 bark = texture(barkMap, buv).rgb;
        base = bark * (material == 3 ? .78 : .58);
        n = heightNormal(n, dot(bark, vec3(.25,.65,.10)), .008);
        rough = .86;
    } else if (material == 11) {
        vec2 wood = texcoord + vec2(tint * .31, tint * .82);
        float warp = texture(noiseAtlas, vec3(wood * vec2(2.8, .85), tint)).g;
        float across = wood.x + .021 * (warp - .5);
        vec2 grain = texture(noiseAtlas, vec3(across * 16.0, wood.y * .48, tint)).rg;
        float pore = texture(noiseAtlas, vec3(across * 55.0, wood.y * 2.9, tint + .31)).g;
        float fleck = texture(noiseAtlas, vec3(wood * vec2(7.6, 2.2), tint + .64)).g;
        float fibres = .57 * grain.g + .23 * pore + .20 * fleck;
        float fibreScale = 91.0;
        float resolved = 1.0 - smoothstep(.55, 1.5, fwidth(across) * fibreScale * 8.0);
        vec2 fine = texture(noiseAtlas, vec3(across * fibreScale, wood.y * 5.8, tint + .46)).rg;
        float tornFibres = resolved * ((fine.g - .46) - .45 * smoothstep(.50, .84, fine.r));
        base = mix(vec3(.125, .059, .019), vec3(.55, .318, .14), fibres);
        base *= (.91 + .11 * tint) * (1.0 + .48 * tornFibres);
        n = heightNormal(n, fibres - .27 * smoothstep(.58, .90, grain.r) + .28 * tornFibres, .0019);
        rough = mix(.72, .87, fleck);
    } else if (material == 6) {
        vec2 wood = texcoord - vec2(.48 + .10 * tint, .55 - .09 * tint);
        vec2 profile = wood * vec2(1.0, .84 + .26 * tint);
        float r = length(profile);
        float irregular = texture(noiseAtlas, vec3(wood * 1.19, tint)).g;
        float growth = r * (116.0 + tint * 49.0) + 3.3 * sin(r * 17.0 + tint * 2.7) + 5.1 * (irregular - .5);
        float contrast = 1.0 - smoothstep(.64, 3.14, fwidth(growth));
        float rings = pow(.5 + .5 * cos(growth), 4.0) * contrast;
        float angle = atan(profile.y, profile.x + 1e-7);
        float splits = 0.0;
        for (int i = 0; i < 4; ++i) {
            vec2 grain = hash2(vec2(float(i), tint * 53.0));
            float crack = cos(angle - (float(i) + grain.x) * 1.570796 + .2 * sin(r * 16.0 + grain.x * 6.28));
            float opening = mix(.001, .004, grain.y);
            splits = max(splits, smoothstep(1.0 - opening, 1.0, crack)
                               * smoothstep(.14 + .28 * grain.y, .48, r));
        }
        float pores = texture(noiseAtlas, vec3(wood * 5.7, tint + .26)).g;
        base = mix(vec3(.29, .165, .080), vec3(.61, .40, .198), .38 + .41 * pores - .36 * rings);
        base *= 1.0 - splits * .73;
        n = heightNormal(n, .26 * pores - .21 * rings - splits, .0018);
        rough = .82;
    } else if (material == 29) {
        vec3 mineral = mix(vec3(.070, .061, .050), vec3(.32, .275, .212), tint);
        float charred = (1.0 - smoothstep(1.15, 2.04, radius)) * (1.0 - smoothstep(.23, .75, tint));
        base = mix(mineral, vec3(.021, .016, .012), charred);
        ao = .45 + .55 * max(n.y, 0.0);
        rough = .86;
    } else if (material == 4) {
        // High-detail fractured boulders with triplanar cliff texture, normal map & subtle top moss
        vec3 w = pow(abs(n), vec3(3.0));
        w /= max(.001, w.x + w.y + w.z);
        vec3 rp = p * 1.45 + vec3(tint * 4.3);
        vec3 col = cliffAlbedo(rp, w);
        n = triplanarNormal(cliffNormal, rp, n, w, .75);
        float moss = smoothstep(.52, .86, n.y) * smoothstep(2.1, 4.5, radius) * (.35 + .65 * texture(noiseAtlas, p * 1.8).g);
        base = mix(vec3(.048, .054, .058) + col * .85, vec3(.065, .108, .042), moss * .65);
        ao = mix(.55, 1.0, smoothstep(-.1, .35, p.y));
        rough = mix(.65 + .13 * col.g, .89, moss);
        f0 = .045;
    } else if (material == 12) {
        vec3 scan = texture(mossRockMaps, vec3(texcoord, 0)).rgb;
        base = mix(scan / 12.92, pow((scan + .055) / 1.055, vec3(2.4)), greaterThan(scan, vec3(.04045)));
        vec3 detail = texture(mossRockMaps, vec3(texcoord, 1)).rgb * 2.0 - 1.0;
        vec2 surface = texture(mossRockMaps, vec3(texcoord, 2)).rg;
        vec3 weights = pow(abs(n), vec3(4.0));
        weights /= dot(weights, vec3(1.0));
        n = perturb(n, texcoord, detail, 1.0);
        // Add only the fine mineral relief. The scan still defines the larger
        // creases and the color variation, including moss and adhered soil.
        float moss = smoothstep(.006, .030, base.g - .81 * base.r);
        n = triplanarNormal(cliffNormal, p * 8.4, n, weights, mix(.32, .095, moss));
        float detailVariance = max(0.0, 1.0 - dot(detail, detail));
        rough = clamp(sqrt(surface.r * surface.r + .32 * detailVariance), .53, .97);
        ao = mix(.37, 1.0, surface.g);
        f0 = .033;
    } else if (material == 9) {
        // Photogrammetry stone firepit with normal map, soot darkening & damp firelight glint
        vec3 pitCol = texture(pitColor, texcoord).rgb;
        n = perturb(n, texcoord, texture(pitNormal, texcoord).rgb * 2.0 - 1.0, .85);
        vec3 toCenter = normalize(vec3(-p.x, 0.0, -p.z) + vec3(1e-4));
        float innerFace = smoothstep(-.1, .65, dot(n, toCenter));
        // Darken soot on inner heat-exposed stone faces & ground base contact
        base = pitCol * mix(.88, .44, innerFace * smoothstep(.05, .32, p.y));
        ao = mix(.59, 1.0, smoothstep(.035, .18, p.y));
        rough = clamp(.66 + .18 * innerFace + .12 * pitCol.g, .62, .92);
        f0 = .04;
    } else if (material == 10) {
        // Ash & hot cinder bed inside the firepit
        vec2 ashUV = p.xz * 2.2;
        vec2 rotatedAshUV = mat2(.80, -.60, .60, .80) * (ashUV * .52) + vec2(.37, .71);
        float ashBlend = smoothstep(.22, .78, texture(noiseAtlas, vec3(ashUV * .16, .25)).g) * .48;
        vec3 ashTex = mix(texture(floorMap, vec3(ashUV, 0.0)).rgb,
                          texture(floorMap, vec3(rotatedAshUV, 0.0)).rgb, ashBlend);
        float centerHeat = 1.0 - smoothstep(.12, .92, radius);
        base = vec3(.045, .040, .038) * (.6 + .8 * ashTex.r);
        float emberVein = charFissure(p.xz * 14.0) * smoothstep(.38, .62, texture(noiseAtlas, vec3(p.xz * 2.8, .3)).g);
        float pulse = .80 + .25 * sin(clockTime * 3.1 + p.x * 9.0 - p.z * 7.0);
        emission = vec3(2.8, .48, .035) * centerHeat * centerHeat * emberVein * pulse;
        rough = .94;
    } else {
        // Material 7: Incandescent jagged charcoal embers
        float fissure = texture(barkMap, p.xz * 2.8 + vec2(p.y * 1.4)).r;
        float coreHeat = 1.0 - smoothstep(.08, .88, radius);
        base = vec3(.022, .016, .014);
        float glow = smoothstep(.04, .32, fissure) * (.35 + .95 * coreHeat) * (.45 + .75 * tint);
        float pulse = flicker(clockTime * .85 + tint * 5.0);
        vec3 coalCol = mix(vec3(2.6, .20, .008), vec3(7.5, 2.2, .18), smoothstep(.45, .95, glow));
        emission = coalCol * glow * pulse;
        rough = .92;
    }

    if (material == 5 || material == 6 || material == 11) {
        // Soot gathers unevenly around the faces exposed to the flame. The
        // char remains on the wood after the active fire goes out.
        vec3 toCenter = normalize(vec3(-p.x, .26, -p.z) + vec3(1e-4));
        float inward = smoothstep(-.38, .57, dot(geometricNormal, toCenter));
        float soot = texture(noiseAtlas, p * 1.34 + tint).g;
        float grain = texture(noiseAtlas, p * 6.7 - tint).g;
        float heat = 1.0 - smoothstep(.13, 1.02, radius + .22 * (soot - .5));
        float charMask = clamp(heat * (.82 + .48 * inward) + .64 * (soot - .5)
                             + .38 * (grain - .5) + .14 * tint, 0.0, 1.0);
        float crust = smoothstep(.19, .62, charMask);
        float ash = smoothstep(.49, .78, grain * .66 + soot * .34);
        vec3 carbon = mix(vec3(.015, .012, .010), vec3(.122, .111, .099), ash);
        base = mix(base * (1.0 - .58 * charMask), carbon, crust);
        if (material != 6) {
            // Checks split along the wood grain. Ash gathers on the cooled
            // plates while only fractured, heat-exposed edges glow.
            vec2 cells = texcoord * vec2(material == 11 ? 31.0 : 24.0, 13.0) + tint * 17.0;
            cells += (texture(noiseAtlas, p * 1.37).rg - .5) * .79;
            float crack = charFissure(cells);
            float hot = smoothstep(.46, .92, charMask) * smoothstep(.45, .75, grain);
            float pulse = .76 + .24 * sin(clockTime * 3.2 + soot * 12.0 + tint * 5.0);
            emission = vec3(3.1, .26, .006) * crack * hot * hot * pulse;
            base *= 1.0 - .78 * crack * crust;
            n = normalize(mix(n, heightNormal(n, grain - crack, .0032), crust));
        }
        rough = mix(rough, .95, charMask);
    }

    if (surfaceWetness > .001) {
        float wet = surfaceWetness * (foliage ? .59 : .88);
        float porosity = foliage ? .16 : .54;
        float film = wet * smoothstep(.25, .94, geometricNormal.y) * .52;
        if (material == 0) {
            porosity = mix(.37, groundPorosity, 1.0 - smoothstep(38.0, 56.0, radius));
            if (radius < 25.0) {
                float soil = texture(noiseAtlas, vec3(p.xz * .84 + .25, .53)).g;
                float flats = smoothstep(.91, .996, geometricNormal.y);
                float retained = smoothstep(.29, .65, soil) * flats * (1.0 - .85 * roots);
                film = mix(film, wet * retained * smoothstep(1.3, 2.3, radius),
                           1.0 - smoothstep(16.0, 25.0, radius));
            }
        }
        base *= 1.0 - wet * (.10 + .46 * porosity) - .12 * film;
        float wetRoughness = foliage ? .43 : mix(.42, .22, film);
        rough = mix(rough, wetRoughness, .38 * wet + .59 * film);
        f0 = mix(f0, .0204, film);
        n = normalize(mix(n, geometricNormal, .58 * film));
    }
    // Integrate the four radiance lobes reduced from the visible flame.
    vec3 fireEnergy = texelFetch(fireLights, ivec2(4, 1), 0).rgb;
    vec3 dFire = firePos - p;
    float fireDistance2 = dot(dFire, dFire);
    vec3 fireLit = vec3(0.0);
    vec3 groundBounce = vec3(0.0);
    if (fireDistance2 < 1024.0 && (hearthGlow > 0.0 || any(greaterThan(fireEnergy, vec3(0.0))))) {
        float localLight = 1.0 - smoothstep(324.0, 1024.0, fireDistance2);
        float vis = fireDistance2 < 529.0 ? shadowAt(p, geometricNormal) : 1.0;
        vis = mix(vis, 1.0, smoothstep(361.0, 529.0, fireDistance2));
        for (int i = 0; i < 4; ++i) {
            vec4 source = texelFetch(fireLights, ivec2(i, 0), 0);
            vec3 delta = source.xyz - p;
            float d2 = dot(delta, delta);
            vec3 l = delta * inversesqrt(max(d2, .001));
            vec3 energy = texelFetch(fireLights, ivec2(i, 1), 0).rgb;
            vec3 incident = energy * mix(12.5, 7.4, daylight) / (.18 + source.w + d2);
            float transmission = sss * (.45 * max(dot(-n,l), .0) + .7 * pow(max(dot(v,-l), .0), 4.0));
            fireLit += incident * (diffuseBRDF(base,n,v,l,rough,f0) + vec3(ggxSpec(n,v,l,rough,f0)) + base * transmission / PI);
        }
        fireLit *= vis;

        // Keep the ember bed behind the stones as the flame dies down.
        vec3 dEmb = emberPos - p;
        float d2Emb = dot(dEmb, dEmb);
        vec3 lEmb = dEmb * inversesqrt(max(d2Emb, 1e-4));
        vec3 embRad = vec3(7.5, 1.6, .16) * hearthGlow * (.94 + .08 * sin(clockTime * 5.2)) / (.40 + d2Emb * 1.75);
        float embVis = mix(vis * .35, 1.0, 1.0 - smoothstep(.58, 1.05, radius));
        float embDiff = max(dot(n, lEmb), 0.0) + sss * .35 * max(dot(-n, lEmb), 0.0);
        fireLit = (fireLit + base * embRad * embVis * embDiff / PI) * localLight;

        // A broad patch of lit soil returns warm light to the outside of the
        // stones and softens the shadows near the hearth. Its reach falls
        // off faster than direct light as the receiver leaves the patch.
        float bounceFalloff = 1.0 / (1.0 + .32 * radius * radius + 2.8 * p.y * p.y);
        float groundView = .22 + .78 * (.5 - .5 * geometricNormal.y);
        groundBounce = fireEnergy * vec3(.42, .39, .31) * (bounceFalloff * groundView * localLight);
    }

    float moonVis = 1.0;
    if (dot(directLight, vec3(1.0)) > .035) moonVis = moonVisibility(p, geometricNormal);
    float moonSpec = ggxSpec(n, v, moonDirection, rough, f0) * (meadowPlant ? .53 : 1.0);
    vec3 diffuseNormal = meadowPlant ? normalize(mix(n, vec3(0.0, 1.0, 0.0), .33)) : n;
    vec3 skyFill = skyIrradiance(diffuseNormal);
    if (meadowPlant) {
        vec3 horizon = skyIrradiance(normalize(vec3(-n.x, .24, -n.z)));
        skyFill = max(skyFill, horizon * .42 + vec3(.012, .018, .007));
    }
    vec3 bounce = groundBounce + fireEnergy * .023 * exp(-radius * .65) * max(.12, n.y * .5 + .5);
    float reflected = environmentReflectance(f0, rough, dot(n, v));
    vec3 reflectedSky = sampleSkyLighting(reflect(-v, n), true, rough);
    vec3 ambient = (base * (skyFill + bounce) * (1.0 - f0) + reflectedSky * reflected) * ao;
    if (meadowPlant) {
        ambient += base * vec3(.045, .058, .026) * (1.0 - .32 * skyWeather.y) * daylight;
    }
    float backLight = max(dot(-n, moonDirection), 0.0);
    float forward = max(dot(-v, moonDirection), 0.0);
    float moonTransmission = sss * backLight * (.67 + 2.2 * forward * forward * forward * forward);
    vec3 moonLit = directLight * moonVis * (diffuseBRDF(base,n,v,moonDirection,rough,f0) + vec3(moonSpec) + base * moonTransmission / PI);
    vec3 radiance = ambient + moonLit + fireLit + emission * hearthGlow;

    color = vec4(radiance, coverage);
    ambientLight = vec4(ambient, 1.0);
    // Reserve alpha for the contact pass. Exclude luminous wood and embers.
    bool receiver = material == 0 || material == 3 || material == 4 ||
                    material == 9 || material == 12 || material == 29;
    directFireLight = vec4(fireLit, receiver ? 1.0 : 0.0);
}
