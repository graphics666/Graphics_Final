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
layout(binding=5) uniform sampler2D floorMap;
layout(binding=6) uniform sampler2D barkMap;
layout(binding=7) uniform sampler2D alpineMap;
layout(binding=8) uniform samplerCube fireShadow;
layout(binding=9) uniform sampler2DArray mossRockMaps;
layout(binding=10) uniform sampler2DArray skyLighting;
layout(binding=11) uniform sampler2D pitNormal;
layout(binding=12) uniform sampler2DArray cliffMaterials;
layout(binding=13) uniform sampler2D cliffNormal;
layout(binding=14) uniform sampler2D floorNormal;
layout(binding=15) uniform sampler2D fireLights;

uniform vec3 eye,moonDirection;
uniform float clockTime;
uniform vec3 skyWeights, skyAngles, directLight, shadowDirection;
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
    float firstLayer = specular && prefilteredSky ? 4.0 : 0.0;
    vec3 clear = vec3(0.0);
    if (skyWeather.x < 1.0) {
        for (int i = 0; i < 3; ++i) {
            if (skyWeights[i] > .001) {
                vec3 coord = vec3(azimuth + skyAngles[i] / (2.0 * PI), elevation, firstLayer + float(i));
                vec3 layer = textureLod(skyLighting, coord, level).rgb;
                if (i == 1)
                    layer *= mix(vec3(1.31, .87, .66), vec3(.92, .94, 1.0), smoothstep(.12, .86, direction.y));
                clear += layer * skyWeights[i];
            }
        }
    }
    if (skyWeather.x <= 0.0) return clear;
    vec3 storm = textureLod(skyLighting, vec3(azimuth, elevation, firstLayer + 3.0), level).rgb;
    vec3 stormTint = skyWeights.x * vec3(.92, .97, 1.0)
                   + skyWeights.y * vec3(.55, .41, .33)
                   + skyWeights.z * vec3(.035, .041, .062);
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
    float grazing = 1.0 - abs(dot(n, -dir));
    // The cube map stores the whole terrain, so a small constant bias lets
    // its depth quantisation re-shadow every terrain strip at grazing angles.
    // Increase the receiver offset with slope and distance while retaining
    // the close contact shadow around the stone ring.
    float bias = .028 + .055 * grazing + .003 * dist;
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
    for (int i = 0; i < 32; ++i) {
        float a = float(i) * 2.3999632 + rot;
        vec3 off = (tangent * cos(a) + bitangent * sin(a)) * sqrt((float(i) + .5) / 32.0) * penumbra;
        float sampleDistance = shadowDistance(dir + off);
        s += smoothstep(dist - bias - .035, dist - bias + .035, sampleDistance);
    }
    return s / 32.0;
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
    vec2 texel = 1.0 / vec2(textureSize(map, 0));
    float visibility = 0.0;
    float softness = .000018 + bias * .16;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            visibility += smoothstep(ref - softness, ref + softness,
                                     texture(map, uv + vec2(x,y) * texel * 1.15).r);
    return visibility / 9.0;
}

float moonVisibility(vec3 p, vec3 n) {
    vec3 right = normalize(cross(-shadowDirection, vec3(0,1,0)));
    vec3 up = cross(right, -shadowDirection);
    float edge = max(abs(dot(p, right)), abs(dot(p, up))) / 44.0;
    float near = edge < .98 ? moonCascade(moonShadowNear, p, n, 44.0, .025) : 1.0;
    if (edge < .82) return near;
    return mix(near, moonCascade(moonShadowFar, p, n, 185.0, .12), smoothstep(.82, .98, edge));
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
    vec3 v = normalize(eye - p);
    bool meadowPlant = material == 1 || material == 8 || (material >= 15 && material <= 17);
    bool foliage = meadowPlant || material == 2 || material == 14 || material == 18 || material == 21;
    if (foliage && dot(n, v) < 0.0) n = -n;
    float radius = length(p.xz);
    float dist = length(p - eye);

    vec3 base = vec3(.14);
    vec3 emission = vec3(0.0);
    float sss = 0.0;
    float rough = .78;
    float f0 = .035;
    float ao = 1.0;
    float coverage = 1.0;
    float daylight = 1.0 - skyWeights.z;
    float roots = 0.0;

    if (material == 0) {
        // Anti-tiled forest floor transitioning organically to alpine meadow & jagged rocky peaks
        vec3 floorCol = sampleNoTile(floorMap, p.xz * .40, .57);
        vec3 meadowCol = sampleNoTile(alpineMap, p.xz * .22 + vec2(.31, .66), .61);
        float earthMask = mix(.22, .94, 1.0 - smoothstep(1.35, 4.8, radius));
        float damp = smoothstep(.29, .69, texture(noiseAtlas, vec3(p.xz * .083 + .18, .37)).g);
        meadowCol *= mix(vec3(1.0), mix(vec3(1.10, 1.06, .73), vec3(.71, .94, .48), damp), daylight);
        float coverBlend = 1.0 - smoothstep(31.0, 38.0, radius);
        if (coverBlend > 0.0) {
            roots = texture(alpineMap, .5 + p.xz / meadowCoverSpan).a;
            earthMask = mix(earthMask, mix(.81, .17, smoothstep(.16, .74, roots)), coverBlend);
            meadowCol *= mix(vec3(1.0), vec3(.67, .85, .47), roots * daylight * coverBlend);
            ao *= 1.0 - .25 * roots * coverBlend;
        }
        earthMask = clamp(earthMask * mix(1.0, mix(.83, 1.14, 1.0 - damp), daylight), 0.0, 1.0);
        base = mix(meadowCol * vec3(.86, .98, .74), floorCol * vec3(.96, .88, .78), earthMask);
        // Scorched soot & dark ash transition immediately inside/around the hearth collar
        float scorch = smoothstep(.78, 1.85, radius);
        base *= mix(.14, .82, scorch);
        // Grounding contact AO right under the firepit stone ring
        float pitContact = 1.0 - .55 * exp(-pow((radius - 1.08) / .24, 2.0));
        ao *= pitContact;
        rough = mix(.86, .66, smoothstep(.18, .65, floorCol.g));

        if (radius < 46.0) {
            vec2 uv1 = p.xz * .40;
            vec2 uv2 = mat2(.80, -.60, .60, .80) * (uv1 * .57) + vec2(.37, .71);
            float blend = smoothstep(.22, .78, texture(noiseAtlas, vec3(uv1 * .16, .25)).g) * .48;
            vec3 n1 = perturb(n, uv1, texture(floorNormal, uv1).rgb * 2.0 - 1.0, .62);
            vec3 n2 = perturb(n, uv2, texture(floorNormal, uv2).rgb * 2.0 - 1.0, .62);
            n = normalize(mix(n1, n2, blend));
        }
        if (radius > 38.0) {
            float mtnBlend = smoothstep(38.0, 56.0, radius);
            vec3 weights = pow(abs(n), vec3(3.0));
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
            float detailStrength = mix(.68, mix(.36, .85, exposedSlope) * (1.0 - .70 * surface.a), survey);
            n = normalize(mix(n, triplanarNormal(cliffNormal, q, n, weights, detailStrength), mtnBlend));

            // Realistic Alpine snowline: settles on gentler ledges & upper couloirs, bare granite on steep crags
            float snowHeight = p.y + 4.2 * sin(p.x * .13 + p.z * .08) + 9.5 * strata + 4.5 * (microRidge - .5);
            float snow = smoothstep(53.0, 68.0, snowHeight) * smoothstep(.28, .69, geometricNormal.y + .18 * strata);
            vec3 granite = vec3(.036, .044, .056) + rock * .76 * (.72 + .55 * microRidge);
            float snowSun = max(dot(geometricNormal, moonDirection), 0.0);
            float sunsetWarmth = skyWeights.y * (1.0 - .72 * skyWeather.y) * smoothstep(.08, .72, snowSun);
            vec3 snowCol = mix(vec3(.66, .76, .92), vec3(1.03, .82, .67), sunsetWarmth)
                          * (.84 + .32 * strata);
            float tundra = (1.0 - smoothstep(20.0, 40.0, p.y)) * smoothstep(.39, .89, geometricNormal.y);
            vec3 exposed = mix(granite, mix(granite * vec3(1.20, 1.06, .91), meadowCol * vec3(.76, .93, .69), tundra), daylight);
            vec3 alpineCol = mix(exposed, snowCol, snow);
            if (survey > 0.0) {
                float grains = dot(rock, vec3(.2126, .7152, .0722));
                vec3 surveyColor = surface.rgb * mix(1.0, .81 + .44 * smoothstep(.06, .50, grains), 1.0 - .80 * surface.a);
                alpineCol = mix(alpineCol, surveyColor, survey);
                snow *= 1.0 - survey;
            }
            base = mix(base, alpineCol, mtnBlend);
            rough = mix(rough, mix(.82, .36, snow), mtnBlend);
            f0 = mix(f0, mix(.035, .06, snow), mtnBlend);
        }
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
        if (material == 15) base = mix(vec3(.080, .122, .056), vec3(.146, .206, .091), tint);
        float h = clamp(texcoord.y, 0.0, 1.0);
        // Thin blades become nearly black at grazing view angles when their
        // root AO and low sunset irradiance are multiplied together. Keep a
        // small green floor and let the silhouette remain darker than the
        // surrounding meadow without turning into ink-like lines.
        ao = mix(.48, 1.0, pow(h, .56));
        base *= mix(.72, 1.08, h);
        float rib = exp(-pow((texcoord.x - .5) * (material == 15 ? 23.0 : 14.0), 2.0));
        float lengthFiber = sin(texcoord.x * 43.0 + .7 * sin(6.0 * h));
        base *= .92 + .08 * rib + .036 * lengthFiber;
        vec3 bladeSide = cross(n, vec3(0,1,0));
        bladeSide *= inversesqrt(max(dot(bladeSide, bladeSide), .001));
        n = normalize(n + bladeSide * ((texcoord.x - .5) * .22));
        rough = mix(.89, .63, h);
        f0 = .025;
        sss = .46 * h;
    } else if (material == 16 || material == 17) {
        float rib = sin(texcoord.x * 23.0 + tint * 2.0);
        base = material == 16 ? mix(vec3(.60, .314, .022), vec3(.94, .622, .058), tint) * (.98 + .047 * rib)
                              : mix(vec3(.29, .118, .013), vec3(.62, .32, .039), tint);
        f0 = .026;
        rough = .72;
        sss = material == 16 ? .62 : .12;
    } else if (material == 2) {
        vec4 twig = texture(branchMap, vec3(texcoord, 0.0));
        if (twig.a < .26) discard;
        coverage = clamp((twig.a - .26) / max(fwidth(twig.a), .025) + .5, 0.0, 1.0);
        base = vec3(.018, .042, .034) + twig.rgb * (.62 + .46 * tint);
        vec3 green = vec3(.010, .025, .009) + twig.rgb * mix(vec3(.67, .91, .55), vec3(.89, 1.15, .74), tint);
        base = mix(base, green, daylight);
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
    } else if (material == 3 || material == 5 || material == 11) {
        vec2 buv = vec2(texcoord.x * 2.4 + tint, texcoord.y * .95);
        vec3 bark = texture(barkMap, buv).rgb;
        base = bark * (material == 3 ? .78 : .58);
        if (material == 11) {
            float fibre = .5 + .5 * sin(texcoord.x * 380.0 + 3.0 * sin(texcoord.y * 8.0 + tint));
            base = mix(vec3(.16,.078,.027), vec3(.34,.20,.082), fibre * .48 + bark.g * .52);
        }
        n = heightNormal(n, dot(bark, vec3(.25,.65,.10)), .008);
        rough = .86;
        if (material == 5 || material == 11) {
            // Charred carbonized inner faces & glowing incandescent ember cracks facing the fire
            vec3 toCenter = normalize(vec3(-p.x, .18, -p.z) + vec3(1e-4));
            float inward = smoothstep(-.25, .65, dot(n, toCenter));
            float heat = (1.0 - smoothstep(.16, .88, radius)) * smoothstep(.08, .58, p.y) * (.45 + .55 * inward);
            float charMask = clamp(heat * 1.35, 0.0, 1.0);
            base = mix(base, vec3(.018, .014, .012), charMask * .92);
            vec2 charUV = vec2(texcoord.x * 12.0, texcoord.y * 15.0);
            charUV += .55 * sin(charUV.yx * vec2(.7,1.1)) + .18 * sin(charUV.yx * 4.3);
            float crack = charFissure(charUV) * smoothstep(.22, .68, texture(noiseAtlas, p * 4.8).g);
            float pulse = .85 + .22 * sin(clockTime * 3.8 + p.x * 7.0 + p.z * 5.0);
            vec3 emberCol = mix(vec3(2.2, .18, .006), vec3(6.5, 1.6, .08), smoothstep(.45, .95, heat * crack));
            emission = emberCol * heat * heat * crack * pulse * .24;
            rough = mix(.82, .95, charMask);
        }
    } else if (material == 6) {
        float r = length(texcoord - .5);
        float growth = 104.0 * r + 1.8 * sin(texcoord.y * 17.0 + tint * 6.28) + .7 * sin(texcoord.x * 31.0);
        float rings = .5 + .5 * sin(growth);
        float angle = atan(texcoord.y - .5, texcoord.x - .5);
        float splits = pow(max(.0, cos(angle * 7.0 + tint * 9.0 + r * 1.7)), 48.0) * smoothstep(.12, .47, r);
        base = mix(vec3(.17, .095, .044), vec3(.34, .21, .10), smoothstep(.18, .72, rings));
        base *= (1.0 - splits * .85) * (.68 + .32 * smoothstep(.05, .44, r));
        n = heightNormal(n, rings * .18 - splits, .0015);
        rough = .84;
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
        n = perturb(n, texcoord, detail, .84);
        rough = clamp(texture(mossRockMaps, vec3(texcoord, 2)).r, .38, .96);
        f0 = .038;
    } else if (material == 9) {
        // Photogrammetry stone firepit with normal map, soot darkening & damp firelight glint
        vec3 pitCol = texture(pitColor, texcoord).rgb;
        n = perturb(n, texcoord, texture(pitNormal, texcoord).rgb * 2.0 - 1.0, .85);
        vec3 toCenter = normalize(vec3(-p.x, 0.0, -p.z) + vec3(1e-4));
        float innerFace = smoothstep(-.1, .65, dot(n, toCenter));
        // Darken soot on inner heat-exposed stone faces & ground base contact
        base = pitCol * mix(.88, .44, innerFace * smoothstep(.05, .32, p.y));
        ao = mix(.38, 1.0, smoothstep(.01, .16, p.y));
        rough = clamp(.66 + .18 * innerFace + .12 * pitCol.g, .62, .92);
        f0 = .04;
    } else if (material == 10) {
        // Ash & hot cinder bed inside the firepit
        vec3 ashTex = sampleNoTile(floorMap, p.xz * 2.2, .52);
        float centerHeat = smoothstep(.92, .12, radius);
        base = vec3(.045, .040, .038) * (.6 + .8 * ashTex.r);
        float emberVein = charFissure(p.xz * 14.0) * smoothstep(.38, .62, texture(noiseAtlas, vec3(p.xz * 2.8, .3)).g);
        float pulse = .80 + .25 * sin(clockTime * 3.1 + p.x * 9.0 - p.z * 7.0);
        emission = vec3(2.8, .48, .035) * centerHeat * centerHeat * emberVein * pulse;
        rough = .94;
    } else {
        // Material 7: Incandescent jagged charcoal embers
        float fissure = texture(barkMap, p.xz * 2.8 + vec2(p.y * 1.4)).r;
        float coreHeat = smoothstep(.88, .08, radius);
        base = vec3(.022, .016, .014);
        float glow = smoothstep(.04, .32, fissure) * (.35 + .95 * coreHeat) * (.45 + .75 * tint);
        float pulse = flicker(clockTime * .85 + tint * 5.0);
        vec3 coalCol = mix(vec3(2.6, .20, .008), vec3(7.5, 2.2, .18), smoothstep(.45, .95, glow));
        emission = coalCol * glow * pulse;
        rough = .92;
    }

    float wet = surfaceWetness * (foliage ? .59 : .88);
    float pooled = 0.0;
    if (material == 0 && radius < 17.0 && wet > .001) {
        float soil = texture(noiseAtlas, vec3(p.xz * .84 + .25, .53)).g;
        float flats = smoothstep(.953, .997, geometricNormal.y);
        pooled = wet * flats * smoothstep(.40, .69, soil) * (1.0 - roots * .89) * smoothstep(1.3, 2.3, radius);
    }
    base *= 1.0 - wet * .35 - pooled * .17;
    rough = mix(rough, foliage ? .43 : .31, wet * .72 + pooled * .22);

    // Integrate the four radiance lobes reduced from the visible flame.
    vec3 fireEnergy = texelFetch(fireLights, ivec2(4, 1), 0).rgb;
    vec3 dFire = firePos - p;
    float d2Fire = dot(dFire, dFire);
    float vis = d2Fire < 529.0 ? shadowAt(p, geometricNormal) : 1.0;
    vec3 fireLit = vec3(0.0);
    for (int i = 0; i < 4; ++i) {
        vec4 source = texelFetch(fireLights, ivec2(i, 0), 0);
        vec3 delta = source.xyz - p;
        float d2 = dot(delta, delta);
        vec3 l = delta * inversesqrt(max(d2, .001));
        vec3 energy = texelFetch(fireLights, ivec2(i, 1), 0).rgb;
        vec3 incident = energy * mix(11.0, 7.4, daylight) / (.18 + source.w + d2);
        float transmission = sss * (.45 * max(dot(-n,l), .0) + .7 * pow(max(dot(v,-l), .0), 4.0));
        fireLit += incident * (diffuseBRDF(base,n,v,l,rough,f0) + vec3(ggxSpec(n,v,l,rough,f0)) + base * transmission / PI);
    }
    fireLit *= vis;

    // Low ember bed bounce lighting (warms inner stone ring, underside of logs & foreground soil)
    vec3 dEmb = emberPos - p;
    float d2Emb = dot(dEmb, dEmb);
    vec3 lEmb = dEmb * inversesqrt(max(d2Emb, 1e-4));
    vec3 embRad = vec3(7.5, 1.6, .16) * hearthGlow * (.94 + .08 * sin(clockTime * 5.2)) / (.40 + d2Emb * 1.75);
    // The ember bed stays inside the ring; it cannot illuminate through the stones.
    float embVis = mix(vis * .35, 1.0, 1.0 - smoothstep(.58, 1.05, radius));
    float embDiff = max(dot(n, lEmb), 0.0) + sss * .35 * max(dot(-n, lEmb), 0.0);
    fireLit += base * embRad * embVis * embDiff / PI;

    float moonVis = 1.0;
    if (dot(directLight, vec3(1.0)) > .035) moonVis = moonVisibility(p, geometricNormal);
    float moonSpec = ggxSpec(n, v, moonDirection, rough, f0) * (meadowPlant ? .53 : 1.0);
    vec3 diffuseNormal = meadowPlant ? normalize(mix(n, vec3(0.0, 1.0, 0.0), .33)) : n;
    vec3 skyFill = skyIrradiance(diffuseNormal);
    if (meadowPlant) {
        vec3 horizon = skyIrradiance(normalize(vec3(-n.x, .24, -n.z)));
        skyFill = max(skyFill, horizon * .42 + vec3(.012, .018, .007));
    }
    vec3 bounce = fireEnergy * .023 * exp(-radius * .65) * max(.12, n.y * .5 + .5);
    float reflected = environmentReflectance(f0, rough, dot(n, v));
    vec3 reflectedSky = sampleSkyLighting(reflect(-v, n), true, rough);
    vec3 ambient = (base * (skyFill + bounce) * (1.0 - f0) + reflectedSky * reflected) * ao;
    if (meadowPlant) {
        // Keep backlit blades readable when the sun is below the ridge. This
        // is a small sky bounce, not an emissive leaf term, so the grass still
        // follows the surrounding exposure and weather colour.
        ambient += base * vec3(.045, .072, .024) * (1.0 - .32 * skyWeather.y);
    }
    float moonTransmission = sss * .32 * max(dot(-n,moonDirection), .0);
    vec3 moonLit = directLight * moonVis * (diffuseBRDF(base,n,v,moonDirection,rough,f0) + vec3(moonSpec) + base * moonTransmission / PI);
    vec3 radiance = ambient + moonLit + fireLit + emission * hearthGlow;

    color = vec4(radiance, coverage);
    ambientLight = vec4(ambient, 1.0);
    directFireLight = vec4(fireLit, 1.0);
}
